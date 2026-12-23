#pragma once
// FM Engine — license and copyright information.
//
// Mirrors Godot's generated core/license.gen.h (MIT licensed): license
// names/bodies consumed by Engine::getLicenseInfo() / getLicenseText(), and
// the structure for component copyright info consumed by
// Engine::getCopyrightInfo(). FM Engine and its ported components are
// released under the MIT license.

// ---- Licenses ----

static const char* const LICENSE_NAMES[] = {
    "MIT",
};

static const char* const LICENSE_BODIES[] = {
    "Permission is hereby granted, free of charge, to any person obtaining a copy\n"
    "of this software and associated documentation files (the \"Software\"), to deal\n"
    "in the Software without restriction, including without limitation the rights\n"
    "to use, copy, modify, merge, publish, distribute, sublicense, and/or sell\n"
    "copies of the Software, and to permit persons to whom the Software is\n"
    "furnished to do so, subject to the following conditions:\n"
    "\n"
    "The above copyright notice and this permission notice shall be included in all\n"
    "copies or substantial portions of the Software.\n"
    "\n"
    "THE SOFTWARE IS PROVIDED \"AS IS\", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR\n"
    "IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,\n"
    "FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE\n"
    "AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER\n"
    "LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING\n"
    "FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS\n"
    "IN THE SOFTWARE.\n",
};

static const int LICENSE_COUNT = 1;

// Full license text returned by Engine::getLicenseText().
static const char* const FM_LICENSE_TEXT =
    "MIT License\n"
    "FM Engine and its ported components.\n"
    "Copyright (c) FM Engine contributors.\n"
    "\n"
    "Permission is hereby granted, free of charge, to any person obtaining a copy\n"
    "of this software and associated documentation files (the \"Software\"), to deal\n"
    "in the Software without restriction, including without limitation the rights\n"
    "to use, copy, modify, merge, publish, distribute, sublicense, and/or sell\n"
    "copies of the Software, and to permit persons to whom the Software is\n"
    "furnished to do so, subject to the following conditions:\n"
    "\n"
    "The above copyright notice and this permission notice shall be included in all\n"
    "copies or substantial portions of the Software.\n"
    "\n"
    "THE SOFTWARE IS PROVIDED \"AS IS\", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR\n"
    "IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,\n"
    "FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE\n"
    "AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER\n"
    "LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING\n"
    "FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS\n"
    "IN THE SOFTWARE.\n";

// ---- Component copyright info ----
// Structure mirrors Godot's generated copyright tables. The table is empty
// for now; add one entry per third-party component as needed.

struct ComponentCopyrightPart {
    const char* const* files;
    int file_count;
    const char* const* copyright_statements;
    int copyright_count;
    const char* license;
};

struct ComponentCopyright {
    const char* name;
    ComponentCopyrightPart* parts;
    int part_count;
};

static ComponentCopyrightPart COPYRIGHT_INFO_PARTS[] = {};
static ComponentCopyright COPYRIGHT_INFO[] = {};

static const int COPYRIGHT_INFO_COUNT = 0;
