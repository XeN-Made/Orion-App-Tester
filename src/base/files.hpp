// ORION App Tester - Files and folders on the PC.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace tester
{

namespace fs = std::filesystem;

// Text in the program is UTF-8 everywhere; a path made from a plain std::string
// would be read in the system's own code page on Windows. Bytes that are no UTF-8 become a
// replacement mark there.
fs::path path_of(std::string_view utf8);
std::string text_of(const fs::path &path); // with forward slashes
#ifdef _WIN32
std::string utf8_of(std::wstring_view text); // as it is
#endif

bool read_file(const fs::path &path, std::string *out, std::string *error = nullptr);
// Makes the folders it needs. Written beside the file first and then renamed, so that
// another program sees the old file or the new one, never half of one.
bool write_file(const fs::path &path, std::string_view bytes, std::string *error = nullptr);
// Makes the file this large, and makes it if it is not there. What is added reads as zeros and
// takes no room, except on a drive that cannot do that (exFAT).
bool size_file(const fs::path &path, std::uint64_t size, std::string *error = nullptr);

struct Copied
{
    std::uint64_t files = 0;
    std::uint64_t bytes = 0;
};

// Copies a file or a whole folder. Links are left out.
bool copy_tree(const fs::path &from, const fs::path &to, Copied *copied, std::string *error);
// Makes to the same as from: copies what differs (by size or time), removes what is not in from.
bool sync_tree(const fs::path &from, const fs::path &to, Copied *copied, std::string *error);
// The same from several folders laid over each other: where two have a file of the
// same name, the later folder's counts.
bool sync_trees(const std::vector<fs::path> &from, const fs::path &to, Copied *copied,
                std::string *error);

// Removes a file, a link or a whole folder. A link goes as a link: what it points to stays.
// A path that is not there is fine.
bool remove_tree(const fs::path &path, std::string *error = nullptr);
// Empties a folder at once, as a drive is empty that was pulled out: a program that reads it
// meanwhile finds everything or nothing, not one file after the other going. What was in it is
// removed from aside, a folder on the same drive that nothing else uses.
bool empty_folder(const fs::path &folder, const fs::path &aside, std::string *error = nullptr);

// Whether path is this folder or lies in it. Neither needs to be there yet.
bool lies_in(const fs::path &path, const fs::path &folder);

bool is_link(const fs::path &path); // a symbolic link or a Windows junction
// Makes link a second name for the folder target (a junction on Windows, which
// needs no special rights), and the folders link is to lie in.
bool link_folder(const fs::path &target, const fs::path &link, std::string *error);

// The folder of whoever uses this PC: C:/Users/<name> or /home/<name>. Empty if there is none.
fs::path user_folder();
// The text with a folder on this PC replaced by a name, in every way it may be written there:
// with slashes of either kind, single or double, and on Windows with any capitals and in the
// PC's own code page. What only begins with the folder's name is another folder and stays.
std::string hide_folder(std::string_view text, const fs::path &folder, std::string_view name);

// What went wrong, in words: "Access is denied." or "No such file or directory".
std::string explain(const std::error_code &code);

} // namespace tester
