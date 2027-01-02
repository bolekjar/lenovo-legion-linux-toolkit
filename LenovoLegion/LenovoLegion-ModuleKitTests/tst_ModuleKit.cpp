// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
/*
 * The views of the drivers of ModuleKit on fake files of the kernel (ModulesDesign.md 2.7): no hardware, no daemon
 */
#include <unistd.h>
#include <DgpuPolicy.h>
#include <PowerSource.h>
#include <FileIO.h>
#include <OtherLimits.h>
#include <CpuGpuLimits.h>
#include <LimitFields.h>
#include <CpuPower.pb.h>
#include <CPUOptions.pb.h>
#include <DataProvider.h>
#include <IModuleHost.h>
#include <GPUPower.pb.h>
#include <PciAddress.h>
#include <ProcessName.h>
#include "../LenovoLegion-Daemon/ProfileKeeper.h"
#include <SysFsDriver.h>
#include <SysFsDataProvider.h>
#include <Drivers/SysFsDriverGPURuntimePM.h>
#include <Drivers/SysFsDriverIGpuFrequency.h>
#include <Drivers/SysFsDriverPcieAspm.h>
#include <Drivers/LegionFirmwareSwitch.h>
#include <Drivers/SysFsDriverLegionCpuGpu.h>
#include <Drivers/SysFsDriverLegionFanMode.h>
#include <Drivers/SysFsDriverLegionOther.h>
#include <Drivers/SysFsDriverLegionMachineInformation.h>
#include <Drivers/SysFsDriverLegionLighting.h>
#include <Drivers/SysFsDriverLegionVpc.h>
#include <Drivers/SysFsDriverGpuConfig.h>
#include <Drivers/SysFsDriverPowerConfig.h>
#include <Drivers/SysFsDriverIntelPowercapRapl.h>
#include <Drivers/SysFsDriverCPUThermal.h>
#include <Drivers/SysFsDriverCPUIntelTcc.h>
#include <Drivers/SysFsDriverCPU.h>
#include <Drivers/SysFsDriverCPUAtom.h>
#include <Drivers/SysFsDriverCPUInfo.h>
#include <Drivers/SysFsDriverCPUIntelUncore.h>
#include <Drivers/SysFsDriverCPUIntelPState.h>
#include <Drivers/SysFsDriverCPUAmdPState.h>
#include <EppPolicies.h>
#include <Ite4ZoneKeyboard.h>
#include <Drivers/SysFsDriverCPUXList.h>
#include <Drivers/SysFsDriverLegionGameZone.h>
#include <Drivers/SysFsDriverLegionHWMon.h>
#include <Drivers/SysFsDriverPowerSuplyBattery0.h>

#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

using namespace LenovoLegionDaemon::Kit;

namespace {

void writeFile(const std::filesystem::path& path,const QByteArray& content)
{
    std::filesystem::create_directories(path.parent_path());

    QFile file(QString::fromStdString(path.string()));

    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write(content);
}

QByteArray readFile(const std::filesystem::path& path)
{
    QFile file(QString::fromStdString(path.string()));

    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

/*
 * A driver with required and optional parts (requiredKeys, validate)
 */
class FakeDriver : public SysFsDriver
{
public:
    FakeDriver(const std::filesystem::path& root) : SysFsDriver("__fake__",root) {}

    void init() override
    {
        clean();

        // The hardware is not there: not available with the reason
        if(!std::filesystem::exists(std::filesystem::path(m_path) / "device"))
        {
            setNotAvailable("no device");
            return;
        }

        m_descriptor["required"] = std::filesystem::path(m_path) / "required";
        m_descriptor["optional"] = std::filesystem::path(m_path) / "optional";
    }

    QSet<QString> requiredKeys() const override { return { "required" }; }
};

// A driver with required keys which finds nothing and does not tell why (a bug of the driver)
class SilentDriver : public SysFsDriver
{
public:
    SilentDriver() : SysFsDriver("__silent__","/nonexistent") {}

    void init() override { clean(); }

    QSet<QString> requiredKeys() const override { return { "required" }; }
};

}

/*
 * A provider for a WriteBatch (the writes which succeed do not use it)
 */
class WriteBatchProvider : public SysFsDataProvider
{
public:
    WriteBatchProvider() : SysFsDataProvider(nullptr,0) {}
};

/*
 * Host of a module for the tests: the timers run when tick() is called
 */
class FakeModuleHost : public LenovoLegionDaemon::Module::IModuleHost
{
public:

    class NullLogger : public LenovoLegionDaemon::Module::ILogger
    {
    public:
        void trace(const QString&) override   {}
        void debug(const QString&) override   {}
        void info(const QString&) override    {}
        void warning(const QString&) override {}
        void error(const QString&) override   {}
    };

    LenovoLegionDaemon::Module::ILogger& logger() override { return m_logger; }
    void addKernelEventFilter(const LenovoLegionDaemon::Module::KernelEvent::Filter&) override {}
    void blockKernelEvents(bool) override {}
    void processPendingKernelEvents(std::chrono::milliseconds) override {}
    void kernelModuleWaiting(const QString&,bool) override {}
    void notify(const QByteArray&) override {}
    void saveSettings() override {}
    void hardwareAvailable() override {}
    void holdAutomation(bool) override {}
    bool reportSkipped(const QString&,const QString&) override { return false; }

    LenovoLegionDaemon::Module::TimerId addTimer(std::chrono::milliseconds,LenovoLegionDaemon::Module::TimerCallback callback) override
    {
        m_timers[++m_next] = std::move(callback);
        return m_next;
    }

    void removeTimer(LenovoLegionDaemon::Module::TimerId id) override { m_timers.erase(id); }

    void tick()
    {
        for(auto& [id,callback] : m_timers)
        {
            callback();
        }
    }

    std::map<LenovoLegionDaemon::Module::TimerId,LenovoLegionDaemon::Module::TimerCallback> m_timers;
    LenovoLegionDaemon::Module::TimerId                                                    m_next = 0;
    NullLogger                                                                             m_logger;
};

/*
 * A provider with a watched state set by the test (the governors of CPUOptions as the message)
 */
class WatchedProvider : public DataProvider
{
public:

    WatchedProvider() : DataProvider(0) {}

    void start(const std::vector<const google::protobuf::FieldDescriptor*>& ignored = {})
    {
        watchChanges(std::chrono::milliseconds(500),[this] { return std::make_unique<legion::messages::CPUOptions>(m_state); },ignored);
    }

    void remember() { rememberWatched(); }
    void stop()     { stopWatching(); }

    legion::messages::CPUOptions m_state;
};

class ModuleKitTest : public QObject
{
    Q_OBJECT

private:

    QTemporaryDir         m_dir;
    std::filesystem::path m_device;

    // The descriptor of SysFsDriverGPURuntimePM for the fake PCI device (all parts or only the required ones)
    SysFsDriver::DescriptorType descriptor(bool optional = true) const
    {
        SysFsDriver::DescriptorType descriptor;

        descriptor["device"]         = m_device;
        descriptor["control"]        = m_device / "power" / "control";
        descriptor["runtime_status"] = m_device / "power" / "runtime_status";
        descriptor["proc"]           = std::filesystem::path(m_dir.path().toStdString()) / "proc";

        if(optional)
        {
            descriptor["runtime_active_time"]    = m_device / "power" / "runtime_active_time";
            descriptor["runtime_suspended_time"] = m_device / "power" / "runtime_suspended_time";
        }

        return descriptor;
    }

private slots:

    void init()
    {
        QVERIFY(m_dir.isValid());

        m_device = std::filesystem::path(m_dir.path().toStdString()) / "0000:02:00.0";

        writeFile(m_device / "power" / "control","auto\n");
        writeFile(m_device / "power" / "runtime_status","suspended\n");
        writeFile(m_device / "power" / "runtime_active_time","1200\n");
        writeFile(m_device / "power" / "runtime_suspended_time","3400\n");
    }

    void runtimePMAddress()
    {
        QCOMPARE(SysFsDriverGPURuntimePM::RuntimePM(descriptor()).address(),PciAddress::parse("0000:02:00.0"));
    }

    void runtimePMStatus()
    {
        const SysFsDriverGPURuntimePM::RuntimePM pm(descriptor());

        QCOMPARE(pm.runtimeStatus(),QString("suspended"));
        QVERIFY(pm.suspended());

        writeFile(m_device / "power" / "runtime_status","suspending\n");
        QVERIFY(pm.suspended());

        writeFile(m_device / "power" / "runtime_status","active\n");
        QVERIFY(!pm.suspended());

        // The GPU gone: not suspended, the status can not be read
        std::filesystem::remove(m_device / "power" / "runtime_status");
        QVERIFY(!pm.suspended());
        QVERIFY_THROWS_EXCEPTION(std::exception,pm.runtimeStatus());
    }

    void runtimePMAutoSuspend()
    {
        const SysFsDriverGPURuntimePM::RuntimePM pm(descriptor());

        QVERIFY(pm.autoSuspend());

        pm.setAutoSuspend(false);
        QCOMPARE(readFile(m_device / "power" / "control"),QByteArray("on"));
        QVERIFY(!pm.autoSuspend());

        pm.setAutoSuspend(true);
        QCOMPARE(readFile(m_device / "power" / "control"),QByteArray("auto"));
        QVERIFY(pm.autoSuspend());
    }

    void runtimePMTimes()
    {
        const auto times = SysFsDriverGPURuntimePM::RuntimePM(descriptor()).runtimeTimes();

        QVERIFY(times.has_value());
        QCOMPARE(times->first,quint64(1200));
        QCOMPARE(times->second,quint64(3400));

        // Without the counters (an optional part) or the GPU gone
        QVERIFY(!SysFsDriverGPURuntimePM::RuntimePM(descriptor(false)).hasRuntimeTimes());
        QVERIFY(!SysFsDriverGPURuntimePM::RuntimePM(descriptor(false)).runtimeTimes().has_value());

        std::filesystem::remove(m_device / "power" / "runtime_suspended_time");
        QVERIFY(!SysFsDriverGPURuntimePM::RuntimePM(descriptor()).runtimeTimes().has_value());
    }

    void runtimePMNvidiaDriver()
    {
        QVERIFY(!SysFsDriverGPURuntimePM::RuntimePM(descriptor()).hasNvidiaDriver());

        auto withDriver = descriptor();
        withDriver["nvidia_information"] = std::filesystem::path(m_dir.path().toStdString()) / "information";

        QVERIFY(SysFsDriverGPURuntimePM::RuntimePM(withDriver).hasNvidiaDriver());
    }

    void requiredKeys()
    {
        FakeDriver driver(m_dir.path().toStdString());

        writeFile(std::filesystem::path(m_dir.path().toStdString()) / "device","1");
        driver.init();
        QVERIFY(driver.notAvailableReason().isEmpty());

        // Only the required part has to exist
        writeFile(std::filesystem::path(m_dir.path().toStdString()) / "required","1");
        driver.validate();

        std::filesystem::remove(std::filesystem::path(m_dir.path().toStdString()) / "required");
        QVERIFY_THROWS_EXCEPTION(SysFsDriver::exception_T,driver.validate());
    }

    void notAvailable()
    {
        const std::filesystem::path root = std::filesystem::path(m_dir.path().toStdString()) / "notavailable";

        std::filesystem::create_directories(root);

        // Not there with the reason: nothing to validate, not loaded, not an error
        FakeDriver driver(root);

        driver.init();
        QCOMPARE(driver.notAvailableReason(),QString("no device"));
        driver.validate();
        QVERIFY(!driver.isLoaded());

        // Found again: the reason removed, the required keys validated
        writeFile(root / "device","1");
        writeFile(root / "required","1");
        driver.init();
        QVERIFY(driver.notAvailableReason().isEmpty());
        driver.validate();
        QVERIFY(driver.isLoaded());

        // Nothing found without a reason: an error (the required keys are missing)
        SilentDriver silent;

        silent.init();
        QVERIFY_THROWS_EXCEPTION(SysFsDriver::exception_T,silent.validate());
    }

    void pciAddress()
    {
        const auto gpu = PciAddress::parse("0000:02:00.0");

        QVERIFY(gpu.has_value());
        QCOMPARE(gpu->bus,quint8(2));
        QCOMPARE(gpu->toString(),std::string("0000:02:00.0"));
        QCOMPARE(PciAddress::parse("10000:00:1f.7"),std::optional<PciAddress>());   // too long
        QCOMPARE(PciAddress::parse("0000:80:1f.7")->toString(),std::string("0000:80:1f.7"));

        for(const char* text : { "", "0000:02:00", "0000:02:00.8", "0000:02:20.0", "0000-02:00.0", "000g:02:00.0" })
        {
            QVERIFY2(!PciAddress::parse(text).has_value(),text);
        }

        // The functions of one slot, the audio function after the GPU
        const auto audio = PciAddress::parse("0000:02:00.1");

        QVERIFY(gpu->sameSlot(*audio));
        QVERIFY(!gpu->sameSlot(*PciAddress::parse("0000:03:00.0")));
        QVERIFY(*gpu < *audio);
    }

    void gameZoneIgpuMode()
    {
        const std::filesystem::path root = std::filesystem::path(m_dir.path().toStdString()) / "gamezone";

        SysFsDriver::DescriptorType descriptor;

        // Without the attribute: not supported, no mode, Default for the policy
        QVERIFY(!SysFsDriverLegionGameZone::GameZone(descriptor).igpuMode().supported());
        QVERIFY(!SysFsDriverLegionGameZone::GameZone(descriptor).igpuMode().current().has_value());
        QCOMPARE(DgpuPolicy::iGpuMode(SysFsDriverLegionGameZone::GameZone(descriptor)),int(DgpuPolicy::IGPU_MODE_DEFAULT));

        descriptor["igpu_mode_current_value"] = root / "igpu_mode" / "current_value";
        descriptor["igpu_mode_supported"]     = root / "igpu_mode" / "supported";

        writeFile(root / "igpu_mode" / "current_value","2\n");
        writeFile(root / "igpu_mode" / "supported","1\n");

        const SysFsDriverLegionGameZone::GameZone gameZone(descriptor);

        QVERIFY(gameZone.igpuMode().supported());
        QCOMPARE(gameZone.igpuMode().current(),std::optional<int>(2));
        QCOMPARE(DgpuPolicy::iGpuMode(gameZone),int(DgpuPolicy::IGPU_MODE_AUTO));

        gameZone.igpuMode().set(1);
        QCOMPARE(readFile(root / "igpu_mode" / "current_value"),QByteArray("1"));
        QVERIFY(DgpuPolicy::released(DgpuPolicy::iGpuMode(gameZone),true));     // iGPU only: also on the full adapter
    }

    void gameZoneAttributes()
    {
        const std::filesystem::path root = std::filesystem::path(m_dir.path().toStdString()) / "gamezone";

        SysFsDriver::DescriptorType descriptor;

        // Without the attributes on the firmware
        {
            const SysFsDriverLegionGameZone::GameZone gameZone(descriptor);

            QVERIFY(!gameZone.gsync().exists());
            QVERIFY(!gameZone.gsync().supported());
            QVERIFY(!gameZone.gsync().optionalValue().has_value());
            QVERIFY_THROWS_EXCEPTION(std::exception,gameZone.gsync().value());
            QVERIFY(!gameZone.other().powerChargeMode().has_value());
            QVERIFY(!gameZone.other().acFitForOc().has_value());
            QVERIFY(!gameZone.other().hasLightControlOwner());
        }

        for(const auto& [key,file,value] : std::initializer_list<std::tuple<const char*,const char*,const char*>> {
                { "smart_fan_current_value", "smart_fan/current_value", "255" }, { "smart_fan_supported", "smart_fan/supported", "1" },
                { "smart_fan_extreme_supported", "smart_fan/extreme_supported", "0" },
                { "disable_tp_current_value", "disable_tp/current_value", "1" }, { "disable_tp_supported", "disable_tp/supported", "1" },
                { "gsync_current_value", "gsync/current_value", "0" }, { "gsync_supported", "gsync/supported", "0" },
                { "other_get_power_charge_mode", "other/get_power_charge_mode", "2" }, { "other_get_thermal_mode", "other/get_thermal_mode", "3" },
                { "other_is_ac_fit_for_oc", "other/is_ac_fit_for_oc", "0" }, { "other_set_light_control_owner", "other/set_light_control_owner", "0" } })
        {
            writeFile(root / file,QByteArray(value) + "\n");
            descriptor[key] = root / file;
        }

        const SysFsDriverLegionGameZone::GameZone gameZone(descriptor);

        QCOMPARE(gameZone.smartFan().mode(),ThermalMode::Custom);
        QVERIFY(gameZone.smartFan().supported());
        QVERIFY(!gameZone.smartFan().extremeSupported());
        QVERIFY(gameZone.disableTouchPad().enabled());
        QVERIFY(gameZone.gsync().exists());
        QVERIFY(!gameZone.gsync().supported());
        QVERIFY(!gameZone.disableWinKey().exists());

        gameZone.smartFan().setMode(ThermalMode::Balanced);
        QCOMPARE(readFile(root / "smart_fan" / "current_value"),QByteArray("2"));
        QCOMPARE(gameZone.smartFan().optionalMode(),std::optional<ThermalMode>(ThermalMode::Balanced));

        gameZone.disableTouchPad().setEnabled(false);
        QCOMPARE(readFile(root / "disable_tp" / "current_value"),QByteArray("0"));
        QVERIFY(!gameZone.disableTouchPad().enabled());

        QCOMPARE(gameZone.other().powerChargeMode(),std::optional<int>(2));
        QCOMPARE(gameZone.other().thermalMode(),ThermalMode::Performance);
        QCOMPARE(gameZone.other().acFitForOc(),std::optional<bool>(false));
        QVERIFY(gameZone.other().hasLightControlOwner());

        gameZone.other().setLightControlOwner(true);
        QCOMPARE(readFile(root / "other" / "set_light_control_owner"),QByteArray("1"));
    }

    void gameZoneDgpu()
    {
        const std::filesystem::path root = std::filesystem::path(m_dir.path().toStdString()) / "gamezone";

        SysFsDriver::DescriptorType descriptor;

        QVERIFY(!SysFsDriverLegionGameZone::GameZone(descriptor).dgpu().known());

        descriptor["dgpu_hwid"]   = root / "gpu" / "dgpu_hwid";
        descriptor["dgpu_notify"] = root / "gpu" / "notify_dgpu_satus";

        writeFile(root / "gpu" / "dgpu_hwid","PCI\\VEN_10DE&DEV_2C58&SUBSYS_FFFFFFFF\n");
        writeFile(root / "gpu" / "notify_dgpu_satus","");

        // Switched off in the BIOS: known by the firmware, not on the PCI bus, without its subsystem
        {
            const SysFsDriverLegionGameZone::GameZone gameZone(descriptor);

            QVERIFY(gameZone.dgpu().known());
            QVERIFY(!gameZone.dgpu().present());
            QVERIFY(!gameZone.dgpu().address().has_value());
            QVERIFY(gameZone.dgpu().withoutSubsystem());

            QVERIFY(gameZone.dgpu().canNotify());
            gameZone.dgpu().notify(false);
            QCOMPARE(readFile(root / "gpu" / "notify_dgpu_satus"),QByteArray("0"));
        }

        // On the PCI bus with its subsystem
        writeFile(root / "gpu" / "dgpu_hwid","PCI\\VEN_10DE&DEV_2C58&SUBSYS_801017AA\n");
        descriptor["dgpu_device"] = m_device;

        const SysFsDriverLegionGameZone::GameZone gameZone(descriptor);

        QVERIFY(gameZone.dgpu().present());
        QVERIFY(!gameZone.dgpu().withoutSubsystem());
        QCOMPARE(gameZone.dgpu().address(),PciAddress::parse("0000:02:00.0"));
    }

    /*
     * The dGPU missing from the PCI bus (DgpuPolicy::absence): BIOS Integrated by the capability data of the iGPU mode
     * (16IAX10H: 7 in Dynamic, 1 in Integrated / Dedicated), the hardware ID without the subsystem only without it; not
     * back in Dynamic while not released (a display on the HDMI port in Default)
     */
    void dgpuAbsence()
    {
        const std::filesystem::path root = std::filesystem::path(m_dir.path().toStdString()) / "absence";

        SysFsDriver::DescriptorType zone;

        zone["dgpu_hwid"] = root / "gpu" / "dgpu_hwid";

        SysFsDriver::DescriptorType capability;

        for(const char* key : { "igpu_modecurrent_value", "igpu_modedefault_value", "igpu_modesupported" })
        {
            capability[key] = root / key;
        }

        writeFile(root / "igpu_modecurrent_value","0\n");
        writeFile(root / "igpu_modedefault_value","0\n");

        const auto absence = [&](const char* hwid,const char* supported,bool onBus,bool released) {
            writeFile(root / "gpu" / "dgpu_hwid",QByteArray(hwid) + "\n");

            SysFsDriver::DescriptorType gameZone = zone;

            if(onBus)
            {
                gameZone["dgpu_device"] = m_device;
            }

            if(supported == nullptr)
            {
                return DgpuPolicy::absence(SysFsDriverLegionGameZone::GameZone(gameZone),nullptr,released);
            }

            writeFile(root / "igpu_modesupported",QByteArray(supported) + "\n");

            const SysFsDriverLegionOther::Other other(capability);

            return DgpuPolicy::absence(SysFsDriverLegionGameZone::GameZone(gameZone),&other,released);
        };

        const char* const full = "PCI\\VEN_10DE&DEV_2C58&SUBSYS_801017AA";
        const char* const none = "PCI\\VEN_10DE&DEV_2C58&SUBSYS_FFFFFFFF";

        // On the bus: nothing to tell
        QCOMPARE(absence(full,"7",true,false),DgpuPolicy::Absence::NONE);
        QCOMPARE(absence(full,"1",true,false),DgpuPolicy::Absence::NONE);    // Dedicated

        // Dynamic: removed on purpose (iGPU only, Auto on the battery) or not back (Default with HDMI)
        QCOMPARE(absence(full,"7",false,true),DgpuPolicy::Absence::NONE);
        QCOMPARE(absence(full,"7",false,false),DgpuPolicy::Absence::NOT_BACK);

        // Integrated: the capability tells it, also with the subsystem
        QCOMPARE(absence(full,"1",false,false),DgpuPolicy::Absence::BIOS_INTEGRATED);
        QCOMPARE(absence(none,"1",false,true),DgpuPolicy::Absence::BIOS_INTEGRATED);

        // Without the capability data: the subsystem
        QCOMPARE(absence(none,nullptr,false,false),DgpuPolicy::Absence::BIOS_INTEGRATED);
        QCOMPARE(absence(full,nullptr,false,false),DgpuPolicy::Absence::NOT_BACK);

        // No dGPU of the firmware
        QCOMPARE(DgpuPolicy::absence(SysFsDriverLegionGameZone::GameZone(SysFsDriver::DescriptorType{}),nullptr,false),DgpuPolicy::Absence::NONE);
    }

    void legionOther()
    {
        const std::filesystem::path root = std::filesystem::path(m_dir.path().toStdString()) / "other";

        SysFsDriver::DescriptorType descriptor;

        // 16IAX10H: a limit with a range, a limit with the steps of the firmware, a switch
        for(const auto& [key,value] : std::initializer_list<std::pair<const char*,const char*>> {
                { "cpu_ltp_limitcurrent_value", "90" }, { "cpu_ltp_limitdefault_value", "1=55,2=90,3=145,255=90,224=160" },
                { "cpu_ltp_limitmin_value", "1=50,2=50,3=50,255=50,224=50" }, { "cpu_ltp_limitmax_value", "1=165,2=165,3=165,255=165,224=165" },
                { "cpu_ltp_limitscalar_increment", "1=1,2=1,3=1,255=1,224=1" }, { "cpu_ltp_limitsupported", "1=1,2=1,3=1,255=7,224=1" },
                { "cpu_ltp_limitsteps", "1=,2=,3=,255=,224=" },
                { "cpu_pl1_taucurrent_value", "56" }, { "cpu_pl1_taudefault_value", "1=56,2=56,3=56,255=56,224=56" },
                { "cpu_pl1_taumin_value", "1=0,2=0,3=0,255=0,224=0" }, { "cpu_pl1_taumax_value", "1=0,2=0,3=0,255=0,224=0" },
                { "cpu_pl1_tauscalar_increment", "1=0,2=0,3=0,255=0,224=0" }, { "cpu_pl1_tausupported", "1=1025,2=1025,3=1025,255=1031,224=1025" },
                { "cpu_pl1_tausteps", "1=,2=,3=,255=20|24|28|32,224=" },
                { "god_mode_fnq_switchablecurrent_value", "1" }, { "god_mode_fnq_switchabledefault_value", "0" },
                { "god_mode_fnq_switchablesupported", "7" } })
        {
            writeFile(root / key,QByteArray(value) + "\n");
            descriptor[key] = root / key;
        }

        const SysFsDriverLegionOther::Other other(descriptor);

        QVERIFY(other.cpuLtpLimit().exists());
        QVERIFY(!other.cpuPpLimit().exists());
        QCOMPARE(other.cpuLtpLimit().value(),90u);
        QCOMPARE(other.cpuLtpLimit().defaults().at(ThermalMode::Extreme),160u);
        QCOMPARE(other.cpuLtpLimit().capabilities().at(ThermalMode::Custom),7u);
        QVERIFY(other.cpuLtpLimit().steps().at(ThermalMode::Custom).isEmpty());     // "<mode>=": no steps
        QCOMPARE(other.cpuPl1Tau().steps().at(ThermalMode::Custom),(QList<quint32>{20,24,28,32}));
        QVERIFY(other.cpuPl1Tau().steps().at(ThermalMode::Quiet).isEmpty());

        QVERIFY(other.godModeFnqSwitchable().writable());
        QVERIFY(other.godModeFnqSwitchable().enabled());
        QVERIFY(!other.flipToStart().exists());

        // The limits in the message: the range or the steps, not both
        legion::messages::CPUPower cpuPower;

        OtherLimits::read(other,OtherLimits::CPU_POWER,cpuPower);

        QVERIFY(!cpuPower.has_cpu_pp_limit());

        const auto& ltp = cpuPower.cpu_ltp_limit().mode_descriptor_map().at(255);

        QCOMPARE(cpuPower.cpu_ltp_limit().current_value(),90u);
        QCOMPARE(ltp.default_value(),90u);
        QCOMPARE(ltp.min_value(),50u);
        QCOMPARE(ltp.max_value(),165u);
        QCOMPARE(ltp.scalar_increment(),1u);
        QCOMPARE(ltp.supported(),7u);
        QCOMPARE(ltp.steps_size(),0);

        const auto& tau = cpuPower.cpu_pl1_tau().mode_descriptor_map().at(255);

        QVERIFY(!tau.has_min_value());
        QVERIFY(!tau.has_max_value());
        QVERIFY(!tau.has_scalar_increment());
        QCOMPARE(tau.supported(),1031u);
        QCOMPARE(tau.steps_size(),4);
        QCOMPARE(cpuPower.cpu_pl1_tau().mode_descriptor_map().at(1).steps_size(),0);

        // The written limits by the table (a limit not in the request is not written)
        writeFile(root / "cpu_pl1_taucurrent_value","56\n");

        legion::messages::CPUPower request;

        request.mutable_cpu_ltp_limit()->set_current_value(120);

        {
            WriteBatchProvider provider;
            SysFsDataProvider::WriteBatch batch(provider);

            OtherLimits::write(batch,other,OtherLimits::CPU_POWER,request);
        }

        QCOMPARE(readFile(root / "cpu_ltp_limitcurrent_value"),QByteArray("120"));
        QCOMPARE(readFile(root / "cpu_pl1_taucurrent_value"),QByteArray("56\n"));

        other.cpuLtpLimit().set(100);
        QCOMPARE(readFile(root / "cpu_ltp_limitcurrent_value"),QByteArray("100"));

        // Another format
        writeFile(root / "cpu_ltp_limitdefault_value","90\n");
        QVERIFY_THROWS_EXCEPTION(std::exception,other.cpuLtpLimit().defaults());
        writeFile(root / "cpu_ltp_limitdefault_value","\n");
        QVERIFY_THROWS_EXCEPTION(std::exception,other.cpuLtpLimit().defaults());
    }

    void cpuList()
    {
        using CpuList::Range;

        QCOMPARE(CpuList::parse("0-3,8,10-11\n"),(std::vector<Range>{ { 0,3 },{ 8,8 },{ 10,11 } }));
        QVERIFY(CpuList::parse("").empty());
        QCOMPARE(CpuList::cpus(CpuList::parse("0-1,4")),(std::vector<int>{ 0,1,4 }));
        QVERIFY_THROWS_EXCEPTION(std::exception,CpuList::parse("0-1-2"));
    }

    void cpuTopology()
    {
        const std::filesystem::path root = std::filesystem::path(m_dir.path().toStdString()) / "cpu";

        writeFile(root / "online","0-15\n");
        writeFile(root / "possible","0-19\n");
        writeFile(root / "smt" / "control","on\n");
        writeFile(root / "smt" / "active","1\n");
        writeFile(root / "cpu_atom" / "cpus","8-15\n");

        const SysFsDriverCPU::CPU cpu(SysFsDriver::DescriptorType{ { "online", root / "online" }, { "possible", root / "possible" },
                                                                  { "smtControl", root / "smt" / "control" }, { "smtActive", root / "smt" / "active" } });

        QCOMPARE(cpu.online(),(std::vector<CpuList::Range>{ { 0,15 } }));
        QCOMPARE(cpu.possible(),(std::vector<CpuList::Range>{ { 0,19 } }));
        QVERIFY(cpu.hasSmt());
        QCOMPARE(cpu.smtControl(),QString("on"));
        QVERIFY(cpu.smtActive());

        cpu.setSmtControl("off");
        QCOMPARE(readFile(root / "smt" / "control"),QByteArray("off"));

        // The kernel without CONFIG_HOTPLUG_SMT: the topology without SMT
        const SysFsDriverCPU::CPU withoutSmt(SysFsDriver::DescriptorType{ { "online", root / "online" }, { "possible", root / "possible" } });

        QCOMPARE(withoutSmt.online().size(),1u);
        QVERIFY(!withoutSmt.hasSmt());
        QVERIFY_THROWS_EXCEPTION(std::exception,withoutSmt.smtControl());

        // The E-cores of a hybrid Intel CPU (the view of SysFsDriverCPUAtom)
        const SysFsDriverCPUAtom::View atom(SysFsDriver::DescriptorType{ { "cpus", root / "cpu_atom" / "cpus" } });

        QCOMPARE(atom.cpus(),(std::vector<CpuList::Range>{ { 8,15 } }));
        QVERIFY(!SysFsDriverCPUAtom::View(SysFsDriver::DescriptorType{ { "cpus", root / "missing" } }).optionalCpus().has_value());
    }

    void ite4ZoneReport()
    {
        using Keyboard = Ite4ZoneKeyboard;

        // Off: static, speed 1, brightness 0, the colors black
        const auto off = Keyboard::report(Keyboard::off());

        QCOMPARE(off[0],uint8_t(0xCC));
        QCOMPARE(off[1],uint8_t(0x16));
        QCOMPARE(off[2],uint8_t(1));
        QCOMPARE(off[3],uint8_t(1));
        QVERIFY(std::all_of(off.begin() + 4,off.end(),[](uint8_t byte) { return byte == 0; }));

        Keyboard::Lights wave;

        wave.effect      = Keyboard::Effect::Wave;
        wave.speed       = 9;                                                // clamped to 4
        wave.brightness  = Keyboard::Brightness::High;
        wave.colors      = { 0xFF0000,0x00FF00,0x0000FF,0x8000FF };
        wave.rightToLeft = true;

        const auto data = Keyboard::report(wave);

        QCOMPARE(data.size(),size_t(33));
        QCOMPARE(data[2],uint8_t(4));
        QCOMPARE(data[3],uint8_t(4));
        QCOMPARE(data[4],uint8_t(2));
        QCOMPARE(data[5],uint8_t(0xFF));                                     // zone 1 red
        QCOMPARE(data[9],uint8_t(0xFF));                                     // zone 2 green
        QCOMPARE(data[13],uint8_t(0xFF));                                    // zone 3 blue
        QCOMPARE(data[14],uint8_t(0x80));                                    // zone 4 red of 0x8000FF
        QCOMPARE(data[18],uint8_t(1));                                       // right to left
        QCOMPARE(data[19],uint8_t(0));

        // Not a wave: no direction
        wave.effect = Keyboard::Effect::Static;
        QCOMPARE(Keyboard::report(wave)[18],uint8_t(0));
        QCOMPARE(Keyboard::report(wave)[19],uint8_t(0));
    }

    void cpuXList()
    {
        const std::filesystem::path root = std::filesystem::path(m_dir.path().toStdString()) / "cpux";

        // CPU0 (no online file, its topology and cpufreq), CPU1 offline (its policy inactive)
        SysFsDriver::DescriptorType cpu0;

        for(const auto& [key,file,value] : std::initializer_list<std::tuple<const char*,const char*,const char*>> {
                { "cpuInfoMinFreq", "cpuinfo_min_freq", "400000" }, { "cpuInfoMaxFreq", "cpuinfo_max_freq", "5400000" },
                { "cpuBaseFreq", "base_frequency", "2700000" }, { "cpuScalingCurFreq", "scaling_cur_freq", "1200000" },
                { "cpuScalingMinFreq", "scaling_min_freq", "400000" }, { "cpuScalingMaxFreq", "scaling_max_freq", "5400000" },
                { "cpuScalingGovernor", "scaling_governor", "powersave" }, { "cpuScalingAvailableGovernors", "scaling_available_governors", "performance powersave" },
                { "clusterId", "cluster_id", "8" }, { "physicalPackageId", "physical_package_id", "0" }, { "coreId", "core_id", "4" },
                { "dieId", "die_id", "0" }, { "clusterCpusList", "cluster_cpus_list", "0-1" }, { "packageCpusList", "package_cpus_list", "0-1" },
                { "dieCpusList", "die_cpus_list", "0-1" }, { "coreCpusList", "core_cpus_list", "0" }, { "coreSiblingsList", "core_siblings_list", "0-1" },
                { "threadSiblingsList", "thread_siblings_list", "0" } })
        {
            writeFile(root / "cpu0" / file,QByteArray(value) + "\n");
            cpu0[key] = root / "cpu0" / file;
        }

        writeFile(root / "cpu1" / "online","0\n");

        SysFsDriver::DescriptorType cpu1 { { "cpuOnline", root / "cpu1" / "online" }, { "cpuScalingMaxFreq", root / "cpu1" / "scaling_max_freq" } };

        const SysFsDriverCPUXList::CPUXList list(SysFsDriver::DescriptorsInVectorType{ cpu0,cpu1 });

        QCOMPARE(list.cpus().size(),2u);

        const auto& first  = list.cpus()[0];
        const auto& second = list.cpus()[1];

        QVERIFY(!first.canGoOffline());
        QVERIFY(first.online());
        QCOMPARE(first.optionalOnline(),std::optional<bool>(true));
        QCOMPARE(first.baseFreq(),2700000u);
        QCOMPARE(first.infoMaxFreq(),5400000u);
        QCOMPARE(first.scalingCurFreq(),1200000u);
        QCOMPARE(first.scalingGovernor(),std::optional<QString>("powersave"));
        QCOMPARE(first.availableGovernors(),std::optional<QStringList>(QStringList{"performance","powersave"}));
        QVERIFY(first.hasTopology());
        QCOMPARE(first.coreId(),4u);
        QCOMPARE(first.clusterId(),8u);

        first.setScalingMaxFreq(4000000);
        QCOMPARE(readFile(root / "cpu0" / "scaling_max_freq"),QByteArray("4000000"));
        first.setScalingGovernor("performance");
        QCOMPARE(readFile(root / "cpu0" / "scaling_governor"),QByteArray("performance"));

        QVERIFY(second.canGoOffline());
        QVERIFY(!second.online());
        QVERIFY(!second.hasTopology());
        QVERIFY(!second.hasBaseFreq());
        QVERIFY(!second.optionalInfoMaxFreq().has_value());
        QVERIFY_THROWS_EXCEPTION(std::exception,second.scalingMaxFreq());

        second.setOnline(true);
        QCOMPARE(readFile(root / "cpu1" / "online"),QByteArray("1"));

        // The online file can not be read
        std::filesystem::remove(root / "cpu1" / "online");
        QVERIFY(!second.optionalOnline().has_value());
    }

    void cpuIntelUncore()
    {
        const std::filesystem::path root = std::filesystem::path(m_dir.path().toStdString()) / "uncore";

        SysFsDriver::DescriptorType descriptor;

        for(const auto& [file,value] : std::initializer_list<std::pair<const char*,const char*>> {
                { "min_freq_khz", "800000" }, { "max_freq_khz", "3800000" }, { "initial_min_freq_khz", "400000" },
                { "initial_max_freq_khz", "4000000" } })
        {
            writeFile(root / "package_00_die_00" / file,QByteArray(value) + "\n");
            descriptor[QString("package_00_die_00/") + file] = root / "package_00_die_00" / file;
        }

        const SysFsDriverCPUIntelUncore::Uncore uncore(descriptor);

        QCOMPARE(uncore.domains().size(),1u);

        const auto& domain = uncore.domains().front();

        QCOMPARE(domain.name(),QString("package_00_die_00"));
        QCOMPARE(domain.minFreq(),800000u);
        QCOMPARE(domain.maxLimit(),4000000u);
        QVERIFY(!domain.hasCurrentFreq());

        domain.setMaxFreq(3000000);
        QCOMPARE(readFile(root / "package_00_die_00" / "max_freq_khz"),QByteArray("3000000"));
    }

    void eppPolicies()
    {
        const std::filesystem::path root = std::filesystem::path(m_dir.path().toStdString()) / "epp";

        SysFsDriver::DescriptorType descriptor;

        // policy0 with the governor performance (issue #6), policy1 with powersave
        for(const auto& [policy,governor,epp,available] : std::initializer_list<std::tuple<const char*,const char*,const char*,const char*>> {
                { "policy0", "performance", "performance", "performance" },
                { "policy1", "powersave", "balance_performance", "default performance balance_performance power custom" } })
        {
            writeFile(root / policy / "scaling_governor",QByteArray(governor) + "\n");
            writeFile(root / policy / "energy_performance_preference",QByteArray(epp) + "\n");
            writeFile(root / policy / "energy_performance_available_preferences",QByteArray(available) + "\n");

            descriptor[QString("epp/") + policy]           = root / policy / "energy_performance_preference";
            descriptor[QString("governor/") + policy]      = root / policy / "scaling_governor";
            descriptor[QString("epp_available/") + policy] = root / policy / "energy_performance_available_preferences";
        }

        const auto policies = CpufreqEppPolicy::of(descriptor);

        QCOMPARE(policies.size(),2u);
        QVERIFY(policies[0].performanceGovernor());
        QCOMPARE(policies[1].available(),(QStringList{"default","performance","balance_performance","power"}));      // not custom
        QCOMPARE(EppPolicies::offered(policies),(QStringList{"performance","default","balance_performance","power"}));
        QCOMPARE(EppPolicies::shown(policies),1);
        QVERIFY(!EppPolicies::fixed(policies));

        const auto plan = EppPolicies::plan(policies,"power");

        QCOMPARE(plan.write,(std::vector<size_t>{ 1 }));
        QCOMPARE(plan.performance,1);

        {
            WriteBatchProvider              provider;
            SysFsDataProvider::WriteBatch   batch(provider);

            QVERIFY(EppPolicies::write(batch,policies,"power","intel_pstate"));
            QVERIFY(!EppPolicies::write(batch,policies,"custom","intel_pstate"));
        }

        QCOMPARE(readFile(root / "policy1" / "energy_performance_preference"),QByteArray("power"));
        QCOMPARE(readFile(root / "policy0" / "energy_performance_preference"),QByteArray("performance\n"));
    }

    void cpuPState()
    {
        const std::filesystem::path root = std::filesystem::path(m_dir.path().toStdString()) / "pstate";

        writeFile(root / "intel" / "status","active\n");
        writeFile(root / "intel" / "no_turbo","0\n");
        writeFile(root / "intel" / "min_perf_pct","9\n");
        writeFile(root / "amd" / "status","active\n");
        writeFile(root / "amd" / "boost","1\n");

        const SysFsDriverCPUIntelPState::IntelPState intel(SysFsDriver::DescriptorType{ { "status", root / "intel" / "status" },
                                                                                       { "no_turbo", root / "intel" / "no_turbo" },
                                                                                       { "min_perf_pct", root / "intel" / "min_perf_pct" } });

        QCOMPARE(intel.status(),QString("active"));
        QVERIFY(!intel.hwpDynamicBoost().exists());
        QCOMPARE(intel.noTurbo().optionalEnabled(),std::optional<bool>(false));
        QCOMPARE(intel.minPerfPct().value(),9u);
        QVERIFY(!intel.maxPerfPct().optionalValue().has_value());

        intel.noTurbo().setEnabled(true);
        QCOMPARE(readFile(root / "intel" / "no_turbo"),QByteArray("1"));

        const SysFsDriverCPUAmdPState::AmdPState amd(SysFsDriver::DescriptorType{ { "status", root / "amd" / "status" },
                                                                                 { "boost", root / "amd" / "boost" } });

        QCOMPARE(amd.status(),QString("active"));
        QVERIFY(!amd.hasPrefcore());
        QCOMPARE(amd.boosts().size(),1u);
        QCOMPARE(amd.boosts().front().name(),QString("amd"));
        QVERIFY(amd.boosts().front().enabled());
        QVERIFY(amd.eppPolicies().empty());

        amd.setStatus("passive");
        QCOMPARE(readFile(root / "amd" / "status"),QByteArray("passive"));
    }

    void cpuInfo()
    {
        const std::filesystem::path root = std::filesystem::path(m_dir.path().toStdString()) / "cpuinfo";

        writeFile(root / "modalias","cpu:type:x86,ven0000fam0006mod00C6:feature:,0000\n");
        writeFile(root / "physical_package_id","0\n");
        writeFile(root / "index0" / "level","1\n");
        writeFile(root / "index0" / "type","Data\n");
        writeFile(root / "index0" / "size","48K\n");

        const SysFsDriverCPUInfo::CPUInfo info(SysFsDriver::DescriptorType{ { "modalias", root / "modalias" }, { "package_id", root / "physical_package_id" } },
                                               SysFsDriver::DescriptorsInVectorType{ { { "cache_level", root / "index0" / "level" },
                                                                                        { "cache_type",  root / "index0" / "type" },
                                                                                        { "cache_size",  root / "index0" / "size" } } });

        QVERIFY(info.modalias().startsWith("cpu:type:x86"));
        QCOMPARE(info.packageId(),0);
        QCOMPARE(info.caches().size(),1u);
        QCOMPARE(info.caches().front().level(),1u);
        QCOMPARE(info.caches().front().type(),QString("Data"));
        QCOMPARE(info.caches().front().size(),QString("48K"));
    }

    void cpuIntelTcc()
    {
        const std::filesystem::path root = std::filesystem::path(m_dir.path().toStdString()) / "tcc";

        writeFile(root / "tcc_offset_degree_celsius","5\n");
        writeFile(root / "temp1_crit","105000\n");

        const SysFsDriverCPUIntelTcc::Tcc tcc(SysFsDriver::DescriptorType{ { "tcc_offset", root / "tcc_offset_degree_celsius" },
                                                                          { "tjmax",      root / "temp1_crit" } });

        QCOMPARE(tcc.offset(),5u);
        QCOMPARE(tcc.optionalOffset(),std::optional<quint32>(5));
        QVERIFY(tcc.hasTjMax());
        QCOMPARE(tcc.tjMax(),105000u);

        tcc.setOffset(10);
        QCOMPARE(readFile(root / "tcc_offset_degree_celsius"),QByteArray("10"));

        // Without coretemp
        const SysFsDriverCPUIntelTcc::Tcc withoutTjMax(SysFsDriver::DescriptorType{ { "tcc_offset", root / "tcc_offset_degree_celsius" } });

        QVERIFY(!withoutTjMax.hasTjMax());

        std::filesystem::remove(root / "tcc_offset_degree_celsius");
        QVERIFY(!tcc.optionalOffset().has_value());
        QVERIFY_THROWS_EXCEPTION(std::exception,tcc.offset());
    }

    void cpuThermal()
    {
        const std::filesystem::path root = std::filesystem::path(m_dir.path().toStdString()) / "thermal";

        SysFsDriver::DescriptorType descriptor;

        // Package 0, its core 8 (threads 4, 5: one file of coretemp), core 12 without its file of the time
        for(const auto& [key,file,value] : std::initializer_list<std::tuple<const char*,const char*,const char*>> {
                { "temperature", "temp1_input", "61000" }, { "tjmax", "temp1_crit", "105000" },
                { "package_count/0", "package_throttle_count", "7" }, { "package_time/0", "package_throttle_total_time_ms", "120" },
                { "core_count/0:8", "core8_throttle_count", "3" }, { "core_time/0:8", "core8_throttle_total_time_ms", "40" },
                { "core_temp/0:8", "temp10_input", "58000" }, { "core_threads/0:8", "thread_siblings_list", "4-5" },
                { "core_count/0:12", "core12_throttle_count", "1" },
                { "thread_temp/4", "temp10_input", "58000" }, { "thread_temp/5", "temp10_input", "58000" } })
        {
            writeFile(root / file,QByteArray(value) + "\n");
            descriptor[key] = root / file;
        }

        const SysFsDriverCPUThermal::Thermal thermal(descriptor);

        QCOMPARE(thermal.temperature(),std::optional<quint64>(61000));
        QCOMPARE(thermal.tjMax(),std::optional<quint64>(105000));
        QVERIFY(thermal.hasThrottleCounters());

        QCOMPARE(thermal.packages().size(),1u);
        QCOMPARE(thermal.packages().front().id(),QString("0"));
        QCOMPARE(thermal.packages().front().count(),std::optional<quint64>(7));
        QCOMPARE(thermal.packages().front().timeMs(),std::optional<quint64>(120));

        QCOMPARE(thermal.cores().size(),2u);

        const auto& core = thermal.cores().front();
        const auto& other = thermal.cores().back();

        QCOMPARE(core.id(),QString("0:12"));                // in the order of the keys
        QCOMPARE(core.coreId(),QString("12"));
        QVERIFY(!core.timeMs().has_value());
        QVERIFY(!core.temperature().has_value());
        QCOMPARE(other.temperature(),std::optional<quint64>(58000));
        QCOMPARE(other.threads(),std::optional<QString>("4-5"));

        const auto threads = thermal.threadTemperatures();

        QCOMPARE(threads.size(),2u);
        QCOMPARE(threads.at(5),std::optional<quint64>(58000));

        // A CPU switched off: its files can not be read
        std::filesystem::remove(root / "core8_throttle_count");
        QVERIFY(!other.count().has_value());

        // AMD: the package temperature only
        const SysFsDriverCPUThermal::Thermal amd(SysFsDriver::DescriptorType{ { "temperature", root / "temp1_input" } });

        QVERIFY(!amd.hasThrottleCounters());
        QVERIFY(!amd.tjMax().has_value());
    }

    void intelPowercapRapl()
    {
        const std::filesystem::path root = std::filesystem::path(m_dir.path().toStdString()) / "powercap";

        SysFsDriver::DescriptorType descriptor;

        // The package domain by the MSR (PL1, PL2) and by the MMIO (PL1 only, disabled)
        for(const auto& [key,value] : std::initializer_list<std::pair<const char*,const char*>> {
                { "ltp_power_limit_uw", "55000000" }, { "ltp_time_window_us", "28000000" }, { "stp_power_limit_uw", "90000000" },
                { "powercapCPUEnergy", "123456789" }, { "max_energy_range", "262143328850" }, { "enabled", "1" },
                { "mmio_ltp_power_limit_uw", "55000000" }, { "mmio_enabled", "0" } })
        {
            writeFile(root / key,QByteArray(value) + "\n");
            descriptor[key] = root / key;
        }

        const SysFsDriverIntelPowercapRapl::Rapl rapl(descriptor);

        QVERIFY(rapl.package().longTerm().exists());
        QVERIFY(rapl.package().shortTerm().exists());
        QVERIFY(!rapl.package().peak().exists());
        QCOMPARE(rapl.package().energy(),quint64(123456789));
        QCOMPARE(rapl.package().maxEnergyRange(),std::optional<quint64>(262143328850));
        QCOMPARE(rapl.package().enabled(),std::optional<bool>(true));

        QVERIFY(!rapl.mmio().optionalEnergy().has_value());
        QVERIFY_THROWS_EXCEPTION(std::exception,rapl.mmio().energy());
        QCOMPARE(rapl.mmio().enabled(),std::optional<bool>(false));

        QString error;

        QVERIFY(rapl.mmio().enable(error));
        QCOMPARE(readFile(root / "mmio_enabled"),QByteArray("1"));

        // Read-only by the udev rule (0440): written, the permissions restored
        const auto limit = root / "ltp_power_limit_uw";

        std::filesystem::permissions(limit,std::filesystem::perms::owner_read | std::filesystem::perms::group_read,std::filesystem::perm_options::replace);

        QVERIFY2(rapl.package().longTerm().setPowerLimitUw(60000000,error),qPrintable(error));
        QCOMPARE(readFile(limit),QByteArray("60000000"));
        QCOMPARE(std::filesystem::status(limit).permissions(),std::filesystem::perms::owner_read | std::filesystem::perms::group_read);

        QVERIFY(rapl.package().longTerm().setTimeWindowUs(32000000,error));
        QCOMPARE(readFile(root / "ltp_time_window_us"),QByteArray("32000000"));

        // A constraint without the file
        QVERIFY(!rapl.package().peak().setPowerLimitUw(1,error));
    }

    void gpuConfig()
    {
        const std::filesystem::path root = std::filesystem::path(m_dir.path().toStdString()) / "gpuconfig";

        writeFile(root / "etc" / "supergfxd.conf","{\"mode\": \"Integrated\"}\n");
        writeFile(root / "etc" / "environment","PATH=/usr/bin\n__NV_PRIME_RENDER_OFFLOAD=1\n");
        writeFile(root / "modprobe" / "nvidia.conf","blacklist nouveau\nblacklist nvidia_drm\noptions nvidia NVreg_DynamicPowerManagement=0\n");
        writeFile(root / "udev" / "50-remove.rules","ACTION==\"add\", ATTR{vendor}==\"0x10de\", ATTR{remove}=\"1\"\n");
        writeFile(root / "proc" / "driver" / "nvidia" / "params","DynamicPowerManagement: 3\nEnableGpuFirmware: 18\n");

        SysFsDriver::DescriptorType descriptor;

        descriptor["proc"]      = root / "proc";
        descriptor["etc"]       = root / "etc";
        descriptor["modprobe0"] = root / "modprobe";
        descriptor["udev0"]     = root / "udev";

        const SysFsDriverGpuConfig::Config config(descriptor);

        QCOMPARE(config.supergfxdMode(),std::string("Integrated"));
        QVERIFY(config.nvidiaLoaded());
        QVERIFY(config.nvidiaInstalled());
        QCOMPARE(config.driverParameters().at("DynamicPowerManagement"),std::string("3"));
        QCOMPARE(config.drmModeset(),std::string());

        const auto blacklists = config.driverBlacklists();

        QCOMPARE(blacklists.size(),1u);                     // not nouveau
        QCOMPARE(blacklists.front().m_text,std::string("blacklist nvidia_drm"));
        QCOMPARE(blacklists.front().m_number,2);

        QCOMPARE(config.removeRules().size(),1u);
        QCOMPARE(config.powerManagementOff().size(),1u);
        QCOMPARE(config.gpuVariables().size(),1u);

        // Without the directories: nothing found
        const SysFsDriverGpuConfig::Config empty(SysFsDriver::DescriptorType{});

        QCOMPARE(empty.supergfxdMode(),std::string());
        QVERIFY(empty.driverBlacklists().empty());
    }

    void legionVpc()
    {
        const std::filesystem::path root = std::filesystem::path(m_dir.path().toStdString()) / "vpc";

        SysFsDriver::DescriptorType descriptor;

        // Conservation mode supported, camera power not supported (no current value), no Fn lock
        for(const auto& [key,value] : std::initializer_list<std::pair<const char*,const char*>> {
                { "conservation_mode_current_value", "1" }, { "conservation_mode_supported", "1" },
                { "camera_power_supported", "0" } })
        {
            writeFile(root / key,QByteArray(value) + "\n");
            descriptor[key] = root / key;
        }

        descriptor["camera_power_current_value"] = root / "camera_power_current_value";

        const SysFsDriverLegionVpc::Vpc vpc(descriptor);

        QVERIFY(vpc.conservationMode().exists());
        QVERIFY(vpc.conservationMode().supported());
        QVERIFY(vpc.conservationMode().enabled());
        QVERIFY(!vpc.fnLock().exists());
        QVERIFY(!vpc.cameraPower().supported());
        QVERIFY_THROWS_EXCEPTION(std::exception,vpc.cameraPower().enabled());

        vpc.conservationMode().setEnabled(false);
        QCOMPARE(readFile(root / "conservation_mode_current_value"),QByteArray("0"));
    }

    void legionLighting()
    {
        const std::filesystem::path root = std::filesystem::path(m_dir.path().toStdString()) / "lighting";

        SysFsDriver::DescriptorType descriptor;

        // The ports light and the keyboard backlight, no Y logo (not controlled by the firmware)
        for(const auto& [key,value] : std::initializer_list<std::pair<const char*,const char*>> {
                { "ports_light_current_value", "1" }, { "ports_light_supported", "1" },
                { "keyboard_backlight_current_value", "2" }, { "keyboard_backlight_supported", "1" },
                { "keyboard_backlight_max_value", "2" } })
        {
            writeFile(root / key,QByteArray(value) + "\n");
            descriptor[key] = root / key;
        }

        const SysFsDriverLegionLighting::Lighting lighting(descriptor);

        QVERIFY(!lighting.logoLight().exists());
        QVERIFY(lighting.portsLight().exists());
        QVERIFY(lighting.portsLight().supported());
        QVERIFY(lighting.portsLight().enabled());

        lighting.portsLight().setEnabled(false);
        QCOMPARE(readFile(root / "ports_light_current_value"),QByteArray("0"));

        QVERIFY(lighting.keyboardBacklight().exists());
        QCOMPARE(lighting.keyboardBacklight().level(),2u);
        QCOMPARE(lighting.keyboardBacklight().maxLevel(),std::optional<quint32>(2));

        lighting.keyboardBacklight().setLevel(1);
        QCOMPARE(readFile(root / "keyboard_backlight_current_value"),QByteArray("1"));

        // Older kernel module: no maximal level
        descriptor.remove("keyboard_backlight_max_value");
        QVERIFY(!SysFsDriverLegionLighting::Lighting(descriptor).keyboardBacklight().maxLevel().has_value());
    }

    void machineInformation()
    {
        const std::filesystem::path root = std::filesystem::path(m_dir.path().toStdString()) / "dmi";

        SysFsDriver::DescriptorType descriptor;

        writeFile(root / "product_name","83F5\n");
        writeFile(root / "sys_vendor","LENOVO\n");

        descriptor["product_name"] = root / "product_name";
        descriptor["sys_vendor"]   = root / "sys_vendor";
        descriptor["product_sku"]  = root / "product_sku";      // not filled by the BIOS: no file

        const SysFsDriverLegionMachineInformation::MachineInformation info(descriptor);

        QCOMPARE(info.productName(),std::optional<QString>("83F5"));
        QCOMPARE(info.sysVendor(),std::optional<QString>("LENOVO"));
        QVERIFY(!info.productSku().has_value());
        QVERIFY(!info.biosRelease().has_value());     // older kernel: not in the descriptor
    }

    void limitTables()
    {
        // Every field of the tables is a limit of the message (the numbers are checked by the compiler, the type here)
        auto check = [](const auto& table,auto message) {
            for(const auto& entry : table.entries)
            {
                QVERIFY2(LimitFields::field<decltype(message)>(entry.field),qPrintable(QString::number(entry.field)));
            }
        };

        check(OtherLimits::CPU_POWER,legion::messages::CPUPower());
        check(OtherLimits::GPU_POWER,legion::messages::GPUPower());
        check(CpuGpuLimits::CPU_POWER,legion::messages::CPUPower());
        check(CpuGpuLimits::GPU_POWER,legion::messages::GPUPower());

        // Not a limit: nullptr, an error when required
        QVERIFY(!LimitFields::field<legion::messages::GPUPower>(legion::messages::GPUPower::kCtgpOffsetFieldNumber));
        QVERIFY_THROWS_EXCEPTION(std::logic_error,LimitFields::requiredField<legion::messages::GPUPower>(legion::messages::GPUPower::kCtgpOffsetFieldNumber));
        QCOMPARE(LimitFields::name<legion::messages::CPUPower>(legion::messages::CPUPower::kCpuLtpLimitFieldNumber),std::string("cpu_ltp_limit"));

        // All limits of the message
        QStringList names;

        LimitFields::forEach<legion::messages::GPUPower>([&names](int number) {
            names.append(QString::fromStdString(LimitFields::name<legion::messages::GPUPower>(number)));
        });

        QCOMPARE(names,(QStringList{"gpu_configurable_tgp","gpu_power_boost","gpu_temperature_limit"}));
    }

    void legionCpuGpu()
    {
        const std::filesystem::path root = std::filesystem::path(m_dir.path().toStdString()) / "cpugpu";

        SysFsDriver::DescriptorType descriptor;

        // Long term with the defaults of the modes, short term with a single default (older kernel module), no peak
        for(const auto& [key,value] : std::initializer_list<std::pair<const char*,const char*>> {
                { "cpu_ltp_limit_current_value", "90" }, { "cpu_ltp_limit_default_value", "1=55,2=90,3=145,255=90" },
                { "cpu_ltp_limit_min_value", "50" }, { "cpu_ltp_limit_max_value", "165" },
                { "cpu_ltp_limit_scalar_increment", "1" }, { "cpu_ltp_limit_supported", "7" },
                { "cpu_stp_limit_current_value", "120" }, { "cpu_stp_limit_default_value", "115" },
                { "cpu_stp_limit_supported", "7" } })
        {
            writeFile(root / key,QByteArray(value) + "\n");
            descriptor[key] = root / key;
        }

        const SysFsDriverLegionCpuGpu::CpuGpu::CPU cpu(descriptor);

        QVERIFY(cpu.cpuLtpLimit().exists());
        QVERIFY(!cpu.cpuPpLimit().exists());
        QVERIFY(!cpu.cpuPpLimit().hasDefaults());
        QCOMPARE(cpu.cpuLtpLimit().value(),90u);
        QCOMPARE(cpu.cpuLtpLimit().minValue(),50u);
        QCOMPARE(cpu.cpuLtpLimit().maxValue(),165u);
        QCOMPARE(cpu.cpuLtpLimit().step(),1u);
        QCOMPARE(cpu.cpuLtpLimit().capability(),7u);

        const auto defaults = cpu.cpuLtpLimit().defaults();

        QCOMPARE(defaults.size(),4u);
        QCOMPARE(defaults.at(ThermalMode::Quiet),55u);
        QCOMPARE(defaults.at(ThermalMode::Custom),90u);

        const auto single = cpu.cpuStpLimit().defaults();

        QCOMPARE(single.size(),1u);
        QCOMPARE(single.at(ThermalMode::Custom),115u);

        QVERIFY(!cpu.cpuStpLimit().optionalStep().has_value());
        QVERIFY_THROWS_EXCEPTION(std::exception,cpu.cpuStpLimit().step());

        cpu.cpuLtpLimit().set(100);
        QCOMPARE(readFile(root / "cpu_ltp_limit_current_value"),QByteArray("100"));
        QCOMPARE(cpu.cpuLtpLimit().optionalValue(),std::optional<quint32>(100));
    }

    void legionFanMode()
    {
        const std::filesystem::path root = std::filesystem::path(m_dir.path().toStdString()) / "fanmode";

        using Table = SysFsDriverLegionFanMode::FanMode::FanCurve::Table;

        SysFsDriver::DescriptorType descriptor;

        // Without the fan curve and the fan full speed (Legion 5 15ACH6H without the fan full speed of the fan mode)
        {
            const SysFsDriverLegionFanMode::FanMode fanMode(descriptor);

            QVERIFY(!fanMode.fanCurve().exists());
            QVERIFY(!fanMode.fanCurve().hasLimits());
            QVERIFY(!fanMode.fanCurve().hasDefault(Table::CPU));
            QVERIFY(!fanMode.fanFullSpeed().exists());
            QVERIFY(!fanMode.fanFullSpeed().supported());
        }

        for(const auto& [key,value] : std::initializer_list<std::pair<const char*,const char*>> {
                { "current_value", "1,2,3,4,5,6,7,8,9,10" }, { "min_value", "0,0,0,1,1,1,2,2,2,3\n" }, { "max_value", "10,10,10,10,10,10,10,10,10,10\n" },
                { "cpu_fan_default", "1=1|2|3,2=4|5|6" }, { "cpu_sensor_default", "1=40|50|60,2=45|55|65" },
                { "gpu_fan_default", "\n" }, { "gpu_sensor_default", "1:40" },
                { "fan_full_speed_current_value", "0" }, { "fan_full_speed_default_value", "0" }, { "fan_full_speed_supported", "1" } })
        {
            writeFile(root / key,QByteArray(value));
            descriptor[key] = root / key;
        }

        const SysFsDriverLegionFanMode::FanMode fanMode(descriptor);
        const auto& fanCurve = fanMode.fanCurve();

        QVERIFY(fanCurve.exists());
        QCOMPARE(fanCurve.points(),(QList<int>{1,2,3,4,5,6,7,8,9,10}));
        QVERIFY(fanCurve.hasLimits());
        QCOMPARE(fanCurve.minValues(),(QList<quint32>{0,0,0,1,1,1,2,2,2,3}));
        QCOMPARE(fanCurve.maxValues().size(),10);

        QVERIFY(fanCurve.hasDefault(Table::CPU));
        QVERIFY(!fanCurve.hasDefault(Table::SYS));
        QCOMPARE(fanCurve.defaultFans(Table::CPU).size(),2u);
        QCOMPARE(fanCurve.defaultFans(Table::CPU).at(2),(QList<quint32>{4,5,6}));
        QCOMPARE(fanCurve.defaultSensors(Table::CPU).at(1),(QList<quint32>{40,50,60}));
        QVERIFY(fanCurve.defaultFans(Table::GPU).empty());
        QVERIFY_THROWS_EXCEPTION(std::exception,fanCurve.defaultSensors(Table::GPU));

        fanCurve.setPoints({2,3,4,5,6,7,8,9,10,10});
        QCOMPARE(readFile(root / "current_value"),QByteArray("2,3,4,5,6,7,8,9,10,10"));

        // Older firmware: the fan table can not be read
        writeFile(root / "current_value","");
        QVERIFY(fanCurve.points().isEmpty());

        QVERIFY(fanMode.fanFullSpeed().exists());
        QVERIFY(fanMode.fanFullSpeed().supported());
        QVERIFY(!fanMode.fanFullSpeed().writable());     // the static 1 of the fan mode
        QVERIFY(!fanMode.fanFullSpeed().enabled());
        fanMode.fanFullSpeed().setEnabled(true);
        QCOMPARE(readFile(root / "fan_full_speed_current_value"),QByteArray("1"));
    }

    void legionFirmwareSwitch()
    {
        const std::filesystem::path root = std::filesystem::path(m_dir.path().toStdString()) / "switch";

        SysFsDriver::DescriptorType descriptor;

        for(const auto& [key,value] : std::initializer_list<std::pair<const char*,const char*>> {
                { "flip_to_startcurrent_value", "1" }, { "flip_to_startdefault_value", "0" }, { "flip_to_startsupported", "7" } })
        {
            writeFile(root / key,QByteArray(value) + "\n");
            descriptor[key] = root / key;
        }

        const LegionFirmwareSwitch flipToStart(descriptor,"flip_to_start");

        QVERIFY(flipToStart.exists());
        QVERIFY(flipToStart.supported());
        QVERIFY(flipToStart.writable());
        QVERIFY(flipToStart.enabled());
        QVERIFY(!flipToStart.enabledByDefault());

        flipToStart.setEnabled(false);
        QCOMPARE(readFile(root / "flip_to_startcurrent_value"),QByteArray("0"));

        // Valid and readable, not settable
        writeFile(root / "flip_to_startsupported","3\n");
        QVERIFY(flipToStart.supported());
        QVERIFY(!flipToStart.writable());

        const LegionFirmwareSwitch missing(descriptor,"over_drive");

        QVERIFY(!missing.exists());
        QVERIFY(!missing.supported());
        QVERIFY(!missing.writable());
    }

    void legionHWMon()
    {
        const std::filesystem::path root = std::filesystem::path(m_dir.path().toStdString()) / "hwmon";

        // Fan 1 and 2, temperatures 1 .. 3: the descriptor of number 3 has no fan
        SysFsDriver::DescriptorsInVectorType descriptors(3);

        for(int i = 1; i <= 3; ++i)
        {
            auto& descriptor = descriptors[i - 1];

            if(i <= 2)
            {
                for(const auto& [name,value] : std::initializer_list<std::pair<QString,QByteArray>> {
                        { "input", QByteArray::number(1000 * i) }, { "min", "0" }, { "max", "5000" }, { "label", "Fan " + QByteArray::number(i) } })
                {
                    const auto path = root / QString("fan%1_%2").arg(i).arg(name).toStdString();

                    writeFile(path,value + "\n");
                    descriptor["fan_" + name] = path;
                }
            }

            for(const auto& [name,value] : std::initializer_list<std::pair<QString,QByteArray>> {
                    { "input", QByteArray::number(40 + i) }, { "label", "Temp " + QByteArray::number(i) } })
            {
                const auto path = root / QString("temp%1_%2").arg(i).arg(name).toStdString();

                writeFile(path,value + "\n");
                descriptor["temp_" + name] = path;
            }
        }

        const SysFsDriverLegionHWMon::HWMon hwMon(descriptors);

        QCOMPARE(hwMon.fans().size(),2u);
        QCOMPARE(hwMon.temps().size(),3u);
        QCOMPARE(hwMon.fans().at(1).label(),QString("Fan 2"));
        QCOMPARE(hwMon.fans().at(1).speed(),2000u);
        QCOMPARE(hwMon.fans().at(0).minSpeed(),0u);
        QCOMPARE(hwMon.fans().at(0).maxSpeed(),5000u);
        QCOMPARE(hwMon.temps().at(2).label(),QString("Temp 3"));
        QCOMPARE(hwMon.temps().at(2).value(),43u);

        std::filesystem::remove(root / "fan1_input");

        QVERIFY_THROWS_EXCEPTION(std::exception,hwMon.fans().at(0).speed());
    }

    void batteryAcOnline()
    {
        const std::filesystem::path online = std::filesystem::path(m_dir.path().toStdString()) / "AC" / "online";

        SysFsDriver::DescriptorType descriptor;

        QVERIFY(!SysFsDriverPowerSuplyBattery0::PowerSuplyBattery0(descriptor).acOnline().has_value());

        descriptor["ac_online"] = online;

        writeFile(online,"1\n");
        QCOMPARE(SysFsDriverPowerSuplyBattery0::PowerSuplyBattery0(descriptor).acOnline(),std::optional<bool>(true));

        writeFile(online,"0\n");
        QCOMPARE(SysFsDriverPowerSuplyBattery0::PowerSuplyBattery0(descriptor).acOnline(),std::optional<bool>(false));

        // Auto: released without the full power adapter only (PowerSource)
        QVERIFY(DgpuPolicy::released(DgpuPolicy::IGPU_MODE_AUTO,false));
        QVERIFY(!DgpuPolicy::released(DgpuPolicy::IGPU_MODE_AUTO,true));
        QVERIFY(DgpuPolicy::released(DgpuPolicy::IGPU_MODE_IGPUONLY,true));
        QVERIFY(DgpuPolicy::keptPowered(DgpuPolicy::IGPU_MODE_AUTO));
        QVERIFY(!DgpuPolicy::keptPowered(DgpuPolicy::IGPU_MODE_DEFAULT));

        // USB-C chargers (16IAX10H: two ports by UCSI): connected when any of them is online, empty without them
        QVERIFY(!SysFsDriverPowerSuplyBattery0::PowerSuplyBattery0(descriptor).usbChargerOnline().has_value());

        const std::filesystem::path port1 = std::filesystem::path(m_dir.path().toStdString()) / "ucsi-source-psy-USBC000:001" / "online";
        const std::filesystem::path port2 = std::filesystem::path(m_dir.path().toStdString()) / "ucsi-source-psy-USBC000:002" / "online";

        descriptor[QString(SysFsDriverPowerSuplyBattery0::PowerSuplyBattery0::USB_ONLINE).append("ucsi-source-psy-USBC000:001")] = port1;
        descriptor[QString(SysFsDriverPowerSuplyBattery0::PowerSuplyBattery0::USB_ONLINE).append("ucsi-source-psy-USBC000:002")] = port2;

        writeFile(port1,"0\n");
        writeFile(port2,"0\n");
        QCOMPARE(SysFsDriverPowerSuplyBattery0::PowerSuplyBattery0(descriptor).usbChargerOnline(),std::optional<bool>(false));

        writeFile(port2,"1\n");
        QCOMPARE(SysFsDriverPowerSuplyBattery0::PowerSuplyBattery0(descriptor).usbChargerOnline(),std::optional<bool>(true));

        // The adapter is not changed by them (the firmware: battery mode on USB-C)
        QCOMPARE(SysFsDriverPowerSuplyBattery0::PowerSuplyBattery0(descriptor).acOnline(),std::optional<bool>(false));
    }

    /*
     * The power source (PowerSource::state): the full adapter by the firmware (ac_fit, without it the charge mode),
     * USB-C, a low wattage adapter (Mains without the full adapter), the battery; without the firmware Mains is the
     * full adapter, nothing known is not a limit (the combinations K1 - K11 of the design)
     */
    void powerSource()
    {
        using PowerSource::State;
        using PowerSource::state;

        const std::optional<bool> none;
        const std::optional<int>  noMode;

        // With the firmware (ac_fit, charge mode the same)
        QCOMPARE(state(false,2,false,false),State::BATTERY);        // K1
        QCOMPARE(state(false,2,false,true), State::USB_C);          // K2 USB-C, the charger does not cover the power
        QCOMPARE(state(false,2,true, true), State::USB_C);          // K3 USB-C with ADP0 online (16IAX10H)
        QCOMPARE(state(false,2,true, false),State::LOW_WATTAGE);    // K4 a weaker barrel adapter
        QCOMPARE(state(true, 1,true, false),State::FULL_ADAPTER);   // K5
        QCOMPARE(state(true, 1,true, true), State::FULL_ADAPTER);   // K6 full adapter and USB-C
        QCOMPARE(state(true, 1,false,none), State::FULL_ADAPTER);   // K7 the firmware is trusted
        QCOMPARE(state(false,2,false,none), State::BATTERY);        // no USB-C power port

        // One of the firmware values only, a contradiction takes ac_fit
        QCOMPARE(state(none, 1,true, false),State::FULL_ADAPTER);
        QCOMPARE(state(none, 2,true, false),State::LOW_WATTAGE);
        QCOMPARE(state(true, noMode,true,false),State::FULL_ADAPTER);
        QCOMPARE(state(true, 2,true, false),State::FULL_ADAPTER);
        QCOMPARE(state(false,1,true, false),State::LOW_WATTAGE);

        // Without the firmware (no Lenovo driver)
        QCOMPARE(state(none,noMode,false,false),State::BATTERY);    // K8
        QCOMPARE(state(none,noMode,false,true), State::USB_C);      // K9
        QCOMPARE(state(none,noMode,true, false),State::FULL_ADAPTER); // K10 as before
        QCOMPARE(state(none,noMode,true, true), State::USB_C);      // K11
        QCOMPARE(state(none,noMode,none,none),  State::FULL_ADAPTER); // nothing known: not a limit
    }

    void batteryValues()
    {
        const std::filesystem::path battery = std::filesystem::path(m_dir.path().toStdString()) / "BAT0";

        SysFsDriver::DescriptorType descriptor;

        descriptor["powerSuplyBattery0"] = battery / "status";

        // Without the status file the status can not be read; the other values are not reported
        QVERIFY_THROWS_EXCEPTION(std::exception,SysFsDriverPowerSuplyBattery0::PowerSuplyBattery0(descriptor).status());
        QVERIFY(!SysFsDriverPowerSuplyBattery0::PowerSuplyBattery0(descriptor).capacity().has_value());
        QVERIFY(!SysFsDriverPowerSuplyBattery0::PowerSuplyBattery0(descriptor).powerNow().has_value());

        writeFile(battery / "status","Discharging\n");
        writeFile(battery / "capacity","87\n");
        writeFile(battery / "model_name","L22X4PG2\n");

        // A battery reporting the charge (uAh) and the current (uA, negative while discharging)
        writeFile(battery / "charge_now","5000000\n");
        writeFile(battery / "charge_full_design","6000000\n");
        writeFile(battery / "voltage_min_design","15000000\n");
        writeFile(battery / "voltage_now","16000000\n");
        writeFile(battery / "current_now","-2000000\n");

        for(const char* file : { "capacity", "model_name", "charge_now", "charge_full_design", "voltage_min_design", "voltage_now", "current_now" })
        {
            descriptor[file] = battery / file;
        }

        {
            const SysFsDriverPowerSuplyBattery0::PowerSuplyBattery0 view(descriptor);

            QCOMPARE(view.status(),QString("Discharging"));
            QCOMPARE(view.capacity(),std::optional<quint32>(87));
            QCOMPARE(view.modelName(),std::optional<QString>("L22X4PG2"));
            QCOMPARE(view.energyNow(),std::optional<quint64>(75000000));          // 5 Ah * 15 V = 75 Wh
            QCOMPARE(view.energyFullDesign(),std::optional<quint64>(90000000));
            QVERIFY(!view.energyFull().has_value());                              // neither the energy nor the charge
            QCOMPARE(view.powerNow(),std::optional<quint32>(32000000));           // |-2 A| * 16 V = 32 W
        }

        // The reported energy and power take precedence
        writeFile(battery / "energy_now","70000000\n");
        writeFile(battery / "power_now","-25000000\n");
        descriptor["energy_now"] = battery / "energy_now";
        descriptor["power_now"]  = battery / "power_now";

        const SysFsDriverPowerSuplyBattery0::PowerSuplyBattery0 view(descriptor);

        QCOMPARE(view.energyNow(),std::optional<quint64>(70000000));
        QCOMPARE(view.powerNow(),std::optional<quint32>(25000000));

        // A value which is not a number is not reported
        writeFile(battery / "capacity","unknown\n");
        QVERIFY(!view.capacity().has_value());
    }

    void watchChanges()
    {
        FakeModuleHost  host;
        WatchedProvider provider;
        int             changes = 0;

        provider.attach(&host,[&changes](const DataProvider::SubsystemEvent& event) {
            if(event.m_action == DataProvider::SubsystemEvent::Action::CHANGED)
            {
                ++changes;
            }
        });

        provider.m_state.add_cpus()->set_governor("powersave");
        provider.start();

        // The same state: no change
        host.tick();
        QCOMPARE(changes,0);

        // Changed by another program: one change
        provider.m_state.mutable_cpus(0)->set_governor("performance");
        host.tick();
        host.tick();
        QCOMPARE(changes,1);

        // An own write remembered: not a change
        provider.m_state.mutable_cpus(0)->set_governor("schedutil");
        provider.remember();
        host.tick();
        QCOMPARE(changes,1);

        // An ignored field: not a change
        provider.stop();
        QVERIFY(host.m_timers.empty());
        provider.start({ legion::messages::CPUOptions_CPUX::descriptor()->FindFieldByName("cpu_online") });
        provider.m_state.mutable_cpus(0)->set_cpu_online(true);
        host.tick();
        QCOMPARE(changes,1);
    }

    void profileKeeper()
    {
        using LenovoLegionDaemon::ProfileKeeper;

        ProfileKeeper                  keeper;
        const ProfileKeeper::Clock::time_point start;

        // At most MAX_RESTORES within WINDOW, per module
        for(int restore = 0; restore < ProfileKeeper::MAX_RESTORES; ++restore)
        {
            QVERIFY(keeper.mayRestore("CPUPState",start + std::chrono::seconds(restore)));
        }

        QVERIFY(!keeper.mayRestore("CPUPState",start + std::chrono::seconds(10)));
        QVERIFY(keeper.mayRestore("CPUFrequency",start + std::chrono::seconds(10)));

        // The oldest restore out of the window: one more
        QVERIFY(keeper.mayRestore("CPUPState",start + ProfileKeeper::WINDOW + std::chrono::seconds(1)));

        // Another profile: counted again
        keeper.reset();
        QVERIFY(keeper.mayRestore("CPUPState",start + std::chrono::seconds(70)));

        // Told once per module and run, also after a reset
        QVERIFY(keeper.firstRestore("CPUPState"));
        QVERIFY(!keeper.firstRestore("CPUPState"));
        keeper.reset();
        QVERIFY(!keeper.firstRestore("CPUPState"));
        QVERIFY(keeper.firstRestore("CPUFrequency"));
    }

    void powerConfig()
    {
        const std::filesystem::path root = std::filesystem::path(m_dir.path().toStdString()) / "power-config";

        SysFsDriver::DescriptorType descriptor;

        descriptor["proc"]           = root / "proc";
        descriptor["cpu"]            = root / "cpu";
        descriptor["systemd_etc"]    = root / "etc";
        descriptor["systemd_units0"] = root / "etc";
        descriptor["systemd_units1"] = root / "lib";
        descriptor["changes"]        = root / "system-changes";
        descriptor["tlp_conf"]       = root / "tlp.conf";
        descriptor["tlp_d"]          = root / "tlp.d";
        descriptor["tuned_etc"]      = root / "tuned-etc";
        descriptor["tuned_lib"]      = root / "tuned-lib";
        descriptor["gamemoded"]      = root / "gamemoded";
        descriptor["gamemode"]       = root / "gamemode.ini";
        descriptor["home"]           = root / "home";

        std::filesystem::create_directories(root / "etc" / "graphical.target.wants");
        std::filesystem::create_directories(root / "lib");
        std::filesystem::create_directories(root / "cpu" / "intel_pstate");
        std::filesystem::create_directories(root / "proc" / "100");
        std::filesystem::create_directories(root / "proc" / "200");

        writeFile(root / "lib" / "power-profiles-daemon.service","[Service]\nType=dbus\nExecStart=/usr/lib/power-profiles-daemon\n");
        writeFile(root / "etc" / "graphical.target.wants" / "power-profiles-daemon.service","");
        writeFile(root / "cpu" / "intel_pstate" / "status","active\n");
        writeFile(root / "proc" / "100" / "cmdline",QByteArrayList{"/usr/lib/power-profiles-daemon","--block-driver=intel_pstate",""}.join('\0'));
        writeFile(root / "proc" / "200" / "cmdline",QByteArrayList{"/usr/bin/python3","-Es","/usr/sbin/tuned","-l",""}.join('\0'));

        const SysFsDriverPowerConfig::Config system(descriptor);

        // Only /proc and the CPU are required: the files of the other programs need not exist (the driver stays available)
        QCOMPARE(SysFsDriverPowerConfig().requiredKeys(),(QSet<QString>{ "proc", "cpu" }));

        // The driver of this system: valid without tuned, TLP, GameMode and the record
        SysFsDriverPowerConfig real;

        real.init();
        real.validate();

        // The service: its unit, enabled, the process and its arguments
        const auto ppd = system.service("power-profiles-daemon","power-profiles-daemon");

        QVERIFY(ppd.m_installed);
        QVERIFY(ppd.m_enabled);
        QVERIFY(ppd.m_running);
        QCOMPARE(ppd.m_arguments,QStringList{ "--block-driver=intel_pstate" });

        // A script of an interpreter with its options
        const auto tuned = system.service("tuned","tuned");

        QVERIFY(!tuned.m_installed);
        QVERIFY(tuned.m_running);
        QCOMPARE(tuned.m_arguments,QStringList{ "-l" });

        QVERIFY(!system.service("tlp","tlp").m_running);

        // A timer: enabled in the .wants of its target, no process without the program
        std::filesystem::create_directories(root / "etc" / "timers.target.wants");
        writeFile(root / "lib" / "legiond-cpuset.timer","[Timer]\nOnBootSec=30\n");
        writeFile(root / "etc" / "timers.target.wants" / "legiond-cpuset.timer","");

        const auto timer = system.service("legiond-cpuset.timer","");

        QVERIFY(timer.m_installed);
        QVERIFY(timer.m_enabled);
        QVERIFY(!timer.m_running);
        QVERIFY(!system.service("legiond-cpuset","").m_installed);

        QCOMPARE(system.eppDriver(),std::string("intel_pstate"));
        QCOMPARE(system.execStart("power-profiles-daemon"),std::string("/usr/lib/power-profiles-daemon"));
        QVERIFY(system.dropIn("power-profiles-daemon").empty());

        // The passive mode of intel_pstate has no EPP
        writeFile(root / "cpu" / "intel_pstate" / "status","passive\n");
        QVERIFY(system.eppDriver().empty());

        // The record of the changes: a change added once, forgotten, the lines it does not know skipped
        using Change = SysFsDriverPowerConfig::Change;

        QCOMPARE(SysFsDriverPowerConfig::unitName("auto-cpufreq"),std::string("auto-cpufreq.service"));
        QCOMPARE(SysFsDriverPowerConfig::unitName("legiond-cpuset.timer"),std::string("legiond-cpuset.timer"));
        QVERIFY(system.changes().empty());

        QString error;

        QVERIFY(system.record({ SysFsDriverPowerConfig::DISABLED, "auto-cpufreq.service" },error));
        QVERIFY(system.record({ SysFsDriverPowerConfig::MASKED, "tlp-pd.service" },error));
        QVERIFY(system.record({ SysFsDriverPowerConfig::DISABLED, "auto-cpufreq.service" },error));
        QCOMPARE(system.changes(),(std::vector<Change>{ { "disabled", "auto-cpufreq.service" }, { "masked", "tlp-pd.service" } }));

        QVERIFY(system.forget({ SysFsDriverPowerConfig::DISABLED, "auto-cpufreq.service" },error));
        QCOMPARE(system.changes(),(std::vector<Change>{ { "masked", "tlp-pd.service" } }));

        writeFile(root / "system-changes",readFile(root / "system-changes") + "enabled foo.service\nbroken\n");
        QCOMPARE(system.changes().size(),size_t(1));

        // Masked: linked to /dev/null in /etc/systemd/system
        QVERIFY(!system.masked("tlp-pd.service"));
        std::filesystem::create_symlink("/dev/null",root / "etc" / "tlp-pd.service");
        QVERIFY(system.masked("tlp-pd.service"));

        // TLP: its drop-in, the files read after it (the drop-ins sorted after it, tlp.conf last)
        std::filesystem::create_directories(root / "tlp.d");
        writeFile(root / "tlp.d" / "00-vendor.conf","CPU_BOOST_ON_AC=0\n");
        writeFile(root / "tlp.d" / "99-user.conf","CPU_BOOST_ON_AC=1\n");
        writeFile(root / "tlp.conf","TLP_ENABLE=1\n");

        QCOMPARE(system.tlpDropIn(),root / "tlp.d" / SysFsDriverPowerConfig::DROP_IN);
        QCOMPARE(system.tlpAfterDropIn(),(std::vector<std::filesystem::path>{ root / "tlp.d" / "99-user.conf", root / "tlp.conf" }));

        // A file of the toolkit: written readable by all, its marker, removed
        QVERIFY(system.writeFile(system.tlpDropIn(),{ QString("# ").append(SysFsDriverPowerConfig::MARKER), "CPU_BOOST_ON_AC=\"\"" },error));
        QVERIFY(SysFsDriverPowerConfig::Config::ownFile(system.tlpDropIn()));
        QVERIFY(!SysFsDriverPowerConfig::Config::ownFile(root / "tlp.conf"));
        QCOMPARE(std::filesystem::status(system.tlpDropIn()).permissions() & std::filesystem::perms::others_read,std::filesystem::perms::others_read);
        QCOMPARE(SysFsDriverPowerConfig::Config::lines(system.tlpDropIn()).at(1),QString("CPU_BOOST_ON_AC=\"\""));
        QVERIFY(system.removeFile(system.tlpDropIn(),error));
        QVERIFY(!std::filesystem::exists(system.tlpDropIn()));
        QVERIFY(system.removeFile(system.tlpDropIn(),error));

        // tuned: no tuned, no custom profiles
        QVERIFY(system.tunedCustomProfiles().empty());

        std::filesystem::create_directories(root / "tuned-lib" / "profiles" / "balanced");
        std::filesystem::create_directories(root / "tuned-lib" / "profiles" / "balanced-battery");
        std::filesystem::create_directories(root / "tuned-etc");
        writeFile(root / "tuned-lib" / "profiles" / "balanced" / "tuned.conf",
                  "[main]\nsummary=General\n\n[cpu]\ngovernor=conservative|powersave\n\n[acpi]\nplatform_profile=balanced\n\n"
                  "[my_cpu]\nenergy_perf_bias=normal\ntype=cpu\n# [commented]\n[audio]\ntimeout=10\n");
        writeFile(root / "tuned-lib" / "profiles" / "balanced-battery" / "tuned.conf","[main]\ninclude=balanced, other\n[cpu]\nboost=0\n");
        writeFile(root / "tuned-etc" / "active_profile","balanced-battery\n");

        // The custom profiles of the newer layout, a profile, its includes and its instances with their types
        QCOMPARE(system.tunedCustomProfiles(),root / "tuned-etc" / "profiles");
        QCOMPARE(system.tunedActive(),QStringList{ "balanced-battery" });
        QVERIFY(!system.tunedProfile("missing").has_value());
        QVERIFY(!system.tunedProfile("../balanced").has_value());

        const auto balanced = system.tunedProfile("balanced");

        QVERIFY(balanced.has_value());
        QVERIFY(balanced->includes.isEmpty());
        QCOMPARE(balanced->instances,(std::vector<std::pair<QString,QString>>{ { "cpu", "cpu" }, { "acpi", "acpi" }, { "my_cpu", "cpu" }, { "audio", "audio" } }));
        QCOMPARE(system.tunedProfile("balanced-battery")->includes,(QStringList{ "balanced", "other" }));

        // A custom profile of /etc takes precedence
        std::filesystem::create_directories(root / "tuned-etc" / "profiles" / "balanced");
        writeFile(root / "tuned-etc" / "profiles" / "balanced" / "tuned.conf","[main]\n");
        QVERIFY(system.tunedProfile("balanced")->instances.empty());
        std::filesystem::remove_all(root / "tuned-etc" / "profiles" / "balanced");

        // The profiles of the toolkit: prefixed, with the marker
        std::filesystem::create_directories(root / "tuned-etc" / "profiles" / "lenovo-legion-balanced");
        std::filesystem::create_directories(root / "tuned-etc" / "profiles" / "lenovo-legion-foreign");
        writeFile(root / "tuned-etc" / "profiles" / "lenovo-legion-balanced" / "tuned.conf",QByteArray("# ") + SysFsDriverPowerConfig::MARKER + "\n");
        writeFile(root / "tuned-etc" / "profiles" / "lenovo-legion-foreign" / "tuned.conf","[main]\n");
        QCOMPARE(system.tunedOwnProfiles(),(std::vector<std::filesystem::path>{ root / "tuned-etc" / "profiles" / "lenovo-legion-balanced" }));

        // ppd.conf: the profiles of [profiles] and [battery], prefixed once and back, the other lines kept
        const QStringList ppdConf = { "[main]", "default=balanced", "sysfs_acpi_monitor=true", "", "[profiles]", "# a comment",
                                  "power-saver=powersave", "balanced = balanced  # default", "performance=throughput-performance",
                                  "", "[battery]", "balanced=balanced-battery" };
        const QStringList prefixed = SysFsDriverPowerConfig::Config::ppdWithPrefix(ppdConf,true);

        QCOMPARE(SysFsDriverPowerConfig::Config::ppdProfiles(ppdConf),(QStringList{ "powersave", "balanced", "throughput-performance", "balanced-battery" }));
        QCOMPARE(prefixed.at(1),QString("default=balanced"));
        QCOMPARE(prefixed.at(6),QString("power-saver=lenovo-legion-powersave"));
        QCOMPARE(prefixed.at(7),QString("balanced = lenovo-legion-balanced  # default"));
        QCOMPARE(prefixed.at(11),QString("balanced=lenovo-legion-balanced-battery"));
        QCOMPARE(SysFsDriverPowerConfig::Config::ppdWithPrefix(prefixed,true),prefixed);
        QCOMPARE(SysFsDriverPowerConfig::Config::ppdWithPrefix(prefixed,false),ppdConf);

        // GameMode: installed, the configuration of the system and the ones of the users
        QVERIFY(!system.gameModeInstalled());
        writeFile(root / "gamemoded","");
        QVERIFY(system.gameModeInstalled());
        QCOMPARE(system.gameModeConf(),root / "gamemode.ini");

        std::filesystem::create_directories(root / "home" / "alice" / ".config");
        std::filesystem::create_directories(root / "home" / "bob");
        writeFile(root / "home" / "alice" / ".config" / "gamemode.ini","[general]\ndesiredgov=performance\n");
        QCOMPARE(system.gameModeUserConfs(),(std::vector<std::filesystem::path>{ root / "home" / "alice" / ".config" / "gamemode.ini" }));
    }

    void processNames()
    {
        const std::filesystem::path proc = std::filesystem::path(m_dir.path().toStdString()) / "proc-names";

        auto process = [&proc](pid_t pid,const QByteArray& cgroup,const QByteArray& cmdline,const std::string& exe) {
            const std::filesystem::path dir = proc / std::to_string(pid);

            std::filesystem::create_directories(dir);
            writeFile(dir / "cgroup",cgroup);
            writeFile(dir / "cmdline",cmdline);

            if(!exe.empty())
            {
                std::filesystem::create_symlink(exe,dir / "exe");
            }
        };

        // A service of the system: its unit
        process(10,"0::/system.slice/power-profiles-daemon.service\n",QByteArrayList{"/usr/lib/power-profiles-daemon",""}.join('\0'),"/usr/lib/power-profiles-daemon");
        QCOMPARE(processName(proc,10,"power-profiles-"),QString("power-profiles-daemon"));

        // A program of the session: its executable, the script of an interpreter
        process(11,"0::/user.slice/user-1000.slice/session-2.scope\n",QByteArrayList{"/usr/bin/qs",""}.join('\0'),"/usr/bin/qs (deleted)");
        QCOMPARE(processName(proc,11,"qs"),QString("qs"));

        process(12,"0::/user.slice/user-1000.slice/session-2.scope\n",QByteArrayList{"/usr/bin/python3","-s","/usr/sbin/tuned-ppd",""}.join('\0'),"/usr/bin/python3.14");
        QCOMPARE(processName(proc,12,"tuned-ppd"),QString("tuned-ppd"));

        // Gone, or no process ID (an older kernel module): comm
        QCOMPARE(processName(proc,13,"gone"),QString("gone"));
        QCOMPARE(processName(proc,0,"old"),QString("old"));

        // The start of a process: starttime (the 22nd field, after a comm with spaces and ')') in clock ticks
        const long ticks = sysconf(_SC_CLK_TCK);

        writeFile(proc / "10" / "stat",QByteArray("10 (power (x) daemon) S 1 10 10 0 -1 4194560 100 0 0 0 1 2 0 0 20 0 3 0 ")
                                           .append(QByteArray::number(qlonglong(ticks) * 42)).append(" 1000 100\n"));
        QCOMPARE(processStart(proc,10),std::optional<std::chrono::nanoseconds>(std::chrono::seconds(42)));
        QVERIFY(!processStart(proc,13).has_value());
        QVERIFY(!processStart(proc,0).has_value());

        // This process: started before now
        timespec now{};

        clock_gettime(CLOCK_BOOTTIME,&now);
        QVERIFY(processStart("/proc",getpid()).value() <= std::chrono::seconds(now.tv_sec) + std::chrono::nanoseconds(now.tv_nsec));
    }

    void pcieAspm()
    {
        const std::filesystem::path policy = std::filesystem::path(m_dir.path().toStdString()) / "policy";

        writeFile(policy,"[default] performance powersave powersupersave\n");

        SysFsDriver::DescriptorType descriptor;
        descriptor["policy"] = policy;

        const SysFsDriverPcieAspm::Aspm aspm(descriptor);
        const auto policies = aspm.policies();

        QCOMPARE(policies.current,QString("default"));
        QCOMPARE(policies.available,QStringList({ "default", "performance", "powersave", "powersupersave" }));

        // The current one written again: allowed on a plain file
        QVERIFY(aspm.changeable());

        aspm.setPolicy("powersave");
        QCOMPARE(readFile(policy),QByteArray("powersave"));
    }

    void igpuFrequencyIntel()
    {
        const std::filesystem::path card = std::filesystem::path(m_dir.path().toStdString()) / "card1";

        SysFsDriver::DescriptorType descriptor;

        descriptor["i915"] = card;

        for(const auto& [key,file,value] : std::initializer_list<std::tuple<const char*,const char*,const char*>> {
                { "min", "gt_min_freq_mhz", "300" }, { "max", "gt_max_freq_mhz", "2000" }, { "rpn", "gt_RPn_freq_mhz", "350" },
                { "rp0", "gt_RP0_freq_mhz", "2250" }, { "boost", "gt_boost_freq_mhz", "2000" }, { "current", "gt_act_freq_mhz", "0" },
                { "idle", "rc6_residency_ms", "123456" }, { "throttle/pl1", "throttle_reason_pl1", "1" },
                { "throttle/thermal", "throttle_reason_thermal", "0" } })
        {
            writeFile(card / file,QByteArray(value) + "\n");
            descriptor[key] = card / file;
        }

        const SysFsDriverIGpuFrequency::Frequency frequency(descriptor);

        QCOMPARE(frequency.driver(),QString("i915"));
        QCOMPARE(frequency.min(),quint32(300));
        QCOMPARE(frequency.max(),quint32(2000));
        QCOMPARE(frequency.rpn(),quint32(350));
        QCOMPARE(frequency.rp0(),quint32(2250));
        QVERIFY(frequency.hasBoost());
        QCOMPARE(frequency.boost(),std::optional<quint32>(2000));
        QVERIFY(!frequency.efficient().has_value());
        QCOMPARE(frequency.current(),std::optional<quint32>(0));
        QCOMPARE(frequency.idleResidencyMs(),std::optional<quint64>(123456));
        QCOMPARE(frequency.throttleReasons(),QStringList({ "pl1", "thermal" }));
        QCOMPARE(frequency.activeThrottleReasons(),QStringList({ "pl1" }));

        frequency.setMax(1800);
        QCOMPARE(readFile(card / "gt_max_freq_mhz"),QByteArray("1800"));
    }

    void igpuFrequencyAmd()
    {
        const std::filesystem::path device = std::filesystem::path(m_dir.path().toStdString()) / "amd";

        SysFsDriver::DescriptorType descriptor;

        descriptor["amdgpu"]    = device;
        descriptor["overdrive"] = device / "pp_od_clk_voltage";
        descriptor["level"]     = device / "power_dpm_force_performance_level";
        descriptor["current"]   = device / "freq1_input";
        descriptor["busy"]      = device / "gpu_busy_percent";

        writeFile(device / "pp_od_clk_voltage","OD_SCLK:\n0:        800Mhz\n1:       2599Mhz\nOD_RANGE:\nSCLK:     800Mhz       2700Mhz\n");
        writeFile(device / "freq1_input","1600000000\n");
        writeFile(device / "gpu_busy_percent","42\n");

        const SysFsDriverIGpuFrequency::Frequency frequency(descriptor);
        const auto overdrive = frequency.overdrive();

        QCOMPARE(frequency.driver(),QString("amdgpu"));
        QVERIFY(overdrive.has_value());
        QCOMPARE(overdrive->min,quint32(800));
        QCOMPARE(overdrive->max,quint32(2599));
        QCOMPARE(overdrive->minLimit,quint32(800));
        QCOMPARE(overdrive->maxLimit,quint32(2700));
        QCOMPARE(frequency.current(),std::optional<quint32>(1600));      // Hz -> MHz
        QCOMPARE(frequency.busyPercent(),std::optional<quint32>(42));

        using Level = SysFsDriverIGpuFrequency::Frequency::PerformanceLevel;

        frequency.setPerformanceLevel(Level::Manual);
        QCOMPARE(readFile(device / "power_dpm_force_performance_level"),QByteArray("manual"));
        frequency.setPerformanceLevel(Level::Auto);
        QCOMPARE(readFile(device / "power_dpm_force_performance_level"),QByteArray("auto"));

        frequency.setSoftMin(900);
        QCOMPARE(readFile(device / "pp_od_clk_voltage"),QByteArray("s 0 900"));
        frequency.setSoftMax(2400);
        QCOMPARE(readFile(device / "pp_od_clk_voltage"),QByteArray("s 1 2400"));
        frequency.restoreOverdrive();
        QCOMPARE(readFile(device / "pp_od_clk_voltage"),QByteArray("r"));
        frequency.commitOverdrive();
        QCOMPARE(readFile(device / "pp_od_clk_voltage"),QByteArray("c"));

        // A text which is not the overdrive table
        writeFile(device / "pp_od_clk_voltage","OD_SCLK:\n");
        QVERIFY(!frequency.overdrive().has_value());
    }

    void fileIO()
    {
        const std::filesystem::path path = std::filesystem::path(m_dir.path().toStdString()) / "value";

        FileIO::write(path,quint32(42));
        QCOMPARE(FileIO::read(path),QString("42"));

        FileIO::write(path,std::string_view("text"));
        QCOMPARE(FileIO::readOptional(path).value_or(QString()),QString("text"));

        QVERIFY(!FileIO::readOptional(path.parent_path() / "missing").has_value());
        QVERIFY_THROWS_EXCEPTION(std::exception,FileIO::read(path.parent_path() / "missing"));

        // A write the kernel refuses (the store returns an error; /dev/full: ENOSPC) throws, as an open failure
        if(std::filesystem::exists("/dev/full"))
        {
            QVERIFY_THROWS_EXCEPTION(std::exception,FileIO::write("/dev/full",quint32(1)));
        }

        QVERIFY_THROWS_EXCEPTION(std::exception,FileIO::write(path.parent_path() / "missing" / "value",quint32(1)));

        // An empty path (the driver has no such file): the same results, not opened
        QVERIFY(!FileIO::readOptional({}).has_value());
        QVERIFY_THROWS_EXCEPTION(std::exception,FileIO::read({}));
        QVERIFY_THROWS_EXCEPTION(std::exception,FileIO::write({},quint32(1)));
    }
};

QTEST_GUILESS_MAIN(ModuleKitTest)

#include "tst_ModuleKit.moc"
