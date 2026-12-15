/*
 * Runtime mod and DLC-undub VFS hook, plus active translation mod metadata
 * (src/kernel/mods.cpp).
 */
#pragma once
#include <filesystem>
#include <string>

bool dod3_dlc_jpvoice();
bool dod3_russian_cp1251();
std::string dod3_menu_language(std::filesystem::path* file, bool* chosen, const char** why);
void dod3_mods_prepare();
void dod3_vfs_data_root(const char* dir);
