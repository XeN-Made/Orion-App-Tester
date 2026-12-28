// PS5 App Tester - Files that are part of the program: the web page and the guide to tests.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "service/texts.hpp"

#include <cstddef>

// The assembler puts the files in as they are. Paths are seen from the project's folder.
#ifdef _WIN32
#define TESTER_SECTION ".section .rdata,\"dr\"\n"
#else
#define TESTER_SECTION ".section .rodata\n"
#endif
#define TESTER_FILE(name, path)                                                                    \
    __asm__(TESTER_SECTION ".globl " #name "\n" #name ":\n.incbin \"" path "\"\n.globl " #name     \
                           "_end\n" #name "_end:\n.byte 0\n.text\n");                              \
    extern "C" const char name[];                                                                  \
    extern "C" const char name##_end[]

TESTER_FILE(tester_web_page, "src/service/page.html");
TESTER_FILE(tester_test_guide, "docs/TESTS.md");

namespace tester
{

std::string_view web_page()
{
    return {tester_web_page, static_cast<std::size_t>(tester_web_page_end - tester_web_page)};
}

std::string_view test_guide()
{
    return {tester_test_guide, static_cast<std::size_t>(tester_test_guide_end - tester_test_guide)};
}

} // namespace tester
