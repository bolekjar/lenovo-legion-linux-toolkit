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
#include <FileIO.h>
#include <SysFsDriver.h>
#include <Drivers/SysFsDriverGPURuntimePM.h>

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
        m_descriptor["required"] = std::filesystem::path(m_path) / "required";
        m_descriptor["optional"] = std::filesystem::path(m_path) / "optional";
    }

    QSet<QString> requiredKeys() const override { return { "required" }; }
};

}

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
        QCOMPARE(SysFsDriverGPURuntimePM::RuntimePM(descriptor()).address(),std::string("0000:02:00.0"));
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

        driver.init();

        // Only the required part has to exist
        writeFile(std::filesystem::path(m_dir.path().toStdString()) / "required","1");
        driver.validate();

        std::filesystem::remove(std::filesystem::path(m_dir.path().toStdString()) / "required");
        QVERIFY_THROWS_EXCEPTION(SysFsDriver::exception_T,driver.validate());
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
    }
};

QTEST_GUILESS_MAIN(ModuleKitTest)

#include "tst_ModuleKit.moc"
