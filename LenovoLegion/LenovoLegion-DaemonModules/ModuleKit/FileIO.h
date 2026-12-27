// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once
/*
 * I/O of the drivers (their views, ModulesDesign.md 2.7): reading and writing of the text files of the kernel (sysfs,
 * procfs, debugfs); binary devices (hidraw, MSR) have their own I/O in their drivers. The same
 * behaviour as the helpers of SysFsDataProvider (they are used by the old code of the providers): read() throws when
 * the file can not be opened, readOptional() is empty then; write() opens the file unbuffered (the error of the store of
 * the kernel), an open failure and a write the kernel refused throw.
 *
 * A text is written as std::string_view only (a string literal would be taken for bool by an overload of a number).
 */
#include "SysFsDataProvider.h"

#include <filesystem>
#include <optional>
#include <string_view>
#include <vector>

namespace LenovoLegionDaemon::Kit::FileIO {

inline QString                read(const std::filesystem::path& path)         { return SysFsDataProvider::getData(path); }
inline std::optional<QString> readOptional(const std::filesystem::path& path) { return SysFsDataProvider::getOptionalData(path); }

inline void write(const std::filesystem::path& path,std::string_view value)               { SysFsDataProvider::setData(path,value); }
inline void write(const std::filesystem::path& path,bool value)                           { SysFsDataProvider::setData(path,value); }
inline void write(const std::filesystem::path& path,quint8 value)                         { SysFsDataProvider::setData(path,value); }
inline void write(const std::filesystem::path& path,quint16 value)                        { SysFsDataProvider::setData(path,value); }
inline void write(const std::filesystem::path& path,quint32 value)                        { SysFsDataProvider::setData(path,value); }
inline void write(const std::filesystem::path& path,quint64 value)                        { SysFsDataProvider::setData(path,value); }
inline void write(const std::filesystem::path& path,qint8 value)                          { SysFsDataProvider::setData(path,value); }
inline void write(const std::filesystem::path& path,qint16 value)                         { SysFsDataProvider::setData(path,value); }
inline void write(const std::filesystem::path& path,qint32 value)                         { SysFsDataProvider::setData(path,value); }
inline void write(const std::filesystem::path& path,qint64 value)                         { SysFsDataProvider::setData(path,value); }
inline void write(const std::filesystem::path& path,const std::vector<quint8>& values)    { SysFsDataProvider::setData(path,values); }
inline void write(const std::filesystem::path& path,const std::vector<quint32>& values)   { SysFsDataProvider::setData(path,values); }

// A string literal: as a text, not as bool
void write(const std::filesystem::path& path,const char* value) = delete;

}
