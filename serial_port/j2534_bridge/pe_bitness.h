// SPDX-License-Identifier: GPL-3.0-only
// Adapted for FastECU from RcusStackwalker/FastECU (see README.md).
#pragma once

// Reads a PE file's IMAGE_FILE_HEADER.Machine field to determine whether it
// is a 32-bit (x86) or 64-bit (x64) image, without LoadLibrary-ing it.
// Returns false if the file can't be opened or isn't a valid PE/COFF image or uses an unsupported CPU.
bool IsDll32Bit(const char *dll_path, bool& out32_bit);
