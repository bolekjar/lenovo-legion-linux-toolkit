// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */

#include "SysFsDriverCPUInfo.h"
#include "../FileIO.h"
#include "../KitLog.h"


namespace LenovoLegionDaemon::Kit {

SysFsDriverCPUInfo::SysFsDriverCPUInfo(): SysFsDriver(DRIVER_NAME,"/sys/devices/system/cpu/",{})
{}

void SysFsDriverCPUInfo::init()
{
    LOG_T(__PRETTY_FUNCTION__);

    clean();

    const std::filesystem::path cpu0_path = std::filesystem::path(m_path).append("cpu0");
    
    if (std::filesystem::exists(std::filesystem::path(m_path).append("modalias"))){
        m_descriptor["modalias"] = std::filesystem::path(m_path).append("modalias");
    }
    
    if (std::filesystem::exists(std::filesystem::path(cpu0_path).append("topology/physical_package_id"))) {
        m_descriptor["package_id"] = std::filesystem::path(cpu0_path).append("topology/physical_package_id");
    }
    
    const std::filesystem::path cache_path = std::filesystem::path(cpu0_path).append("cache");
    if (std::filesystem::exists(cache_path)) {

        LOG_D(QString("Found CPU Info cache driver in path: ") + cache_path.c_str());

        for (int i = 0; i < 10; i++) {
            std::string index_path = std::filesystem::path(cache_path).append("index").string() + std::to_string(i);

            if (std::filesystem::exists(index_path) && std::filesystem::is_directory(index_path)) {
                DescriptorType cache_descriptor;

                if (std::filesystem::exists(std::filesystem::path(index_path).append("level"))) {
                    cache_descriptor["cache_level"] = std::filesystem::path(index_path).append("level");
                }

                if (std::filesystem::exists(std::filesystem::path(index_path).append("type"))) {
                    cache_descriptor["cache_type"] = std::filesystem::path(index_path).append("type");
                }

                if (std::filesystem::exists(std::filesystem::path(index_path).append("size"))) {
                    cache_descriptor["cache_size"] = std::filesystem::path(index_path).append("size");
                }

                if (!cache_descriptor.empty()) {
                    m_descriptorsInVector.push_back(cache_descriptor);
                }
            }
        }
    }
}


SysFsDriverCPUInfo::CPUInfo::CPUInfo(const SysFsDriver::DescriptorType& descriptor,const SysFsDriver::DescriptorsInVectorType& caches) :
    m_modalias(descriptor.value("modalias")),
    m_package_id(descriptor.value("package_id"))
{
    for(const auto& cache : caches)
    {
        m_caches.emplace_back(cache);
    }
}

QString SysFsDriverCPUInfo::CPUInfo::modalias() const { return FileIO::read(m_modalias); }
int     SysFsDriverCPUInfo::CPUInfo::packageId() const { return FileIO::read(m_package_id).toInt(); }

quint32 SysFsDriverCPUInfo::CPUInfo::Cache::level() const { return FileIO::read(m_level).toUInt(); }
QString SysFsDriverCPUInfo::CPUInfo::Cache::type() const  { return FileIO::read(m_type); }
QString SysFsDriverCPUInfo::CPUInfo::Cache::size() const  { return FileIO::read(m_size); }

}
