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
 * procfs, debugfs); binary devices (hidraw, MSR) have their own I/O in their drivers. read() throws when the file can
 * not be opened, readOptional() is empty then; write() opens the file unbuffered (the error of the store of the
 * kernel), an open failure and a write the kernel refused throw.
 *
 * A text is written as std::string_view only (a string literal would be taken for bool by an overload of a number).
 */
#include "DataProvider.h"

#include <QString>

#include <filesystem>
#include <optional>
#include <string_view>
#include <vector>

namespace LenovoLegionDaemon::Kit::FileIO {

enum ERROR_CODES : int {
    OPEN_FOR_READING_ERROR = 1,
    OPEN_FOR_WRITING_ERROR = 2,
    WRITE_ERROR            = 3,     // the kernel refused the value (its store returned an error)
};

// Trimmed; read() throws (DataProvider::exception_T) when the file can not be opened or the path is empty (the driver
// has no such file), readOptional() is empty then
QString                read(const std::filesystem::path& path);
std::optional<QString> readOptional(const std::filesystem::path& path);

void write(const std::filesystem::path& path,std::string_view value);
void write(const std::filesystem::path& path,bool value);                           // "1" / "0"
void write(const std::filesystem::path& path,quint8 value);
void write(const std::filesystem::path& path,quint16 value);
void write(const std::filesystem::path& path,quint32 value);
void write(const std::filesystem::path& path,quint64 value);
void write(const std::filesystem::path& path,qint8 value);
void write(const std::filesystem::path& path,qint16 value);
void write(const std::filesystem::path& path,qint32 value);
void write(const std::filesystem::path& path,qint64 value);
void write(const std::filesystem::path& path,const std::vector<quint8>& values);    // "1,2,3"
void write(const std::filesystem::path& path,const std::vector<quint32>& values);

// A string literal: as a text, not as bool
void write(const std::filesystem::path& path,const char* value) = delete;

}
