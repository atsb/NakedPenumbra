/*
 * Copyright (C) 2006-2010 - Frictional Games
 *
 * This file is part of HPL1 Engine.
 *
 * HPL1 Engine is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * HPL1 Engine is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with HPL1 Engine.  If not, see <http://www.gnu.org/licenses/>.
 */
#if !defined(WIN32) && !defined(_WIN32)

#include "Implementation/Platform.h"
#include "System/LowLevelSystem.h"

#include <dirent.h>
#include <ctype.h>
#include <fnmatch.h>
#include <stdio.h>
#include <sys/stat.h>

namespace {
    bool WildcardMatchCaseInsensitive(const char* pattern, const char* str)
    {
        if (!pattern || !str) return false;
        while (*pattern)
        {
            if (*pattern == '*')
            {
                ++pattern;
                if (!*pattern) return true;
                while (*str)
                {
                    if (WildcardMatchCaseInsensitive(pattern, str)) return true;
                    ++str;
                }
                return false;
            }
            if (!*str) return false;
            if (*pattern != '?' && tolower((unsigned char)*pattern) != tolower((unsigned char)*str))
                return false;
            ++pattern;
            ++str;
        }
        return *str == '\0';
    }
}

namespace hpl {

    long Platform::FileLength(const tWString& asFileName)
    {
        tString sFile = cString::To8Char(asFileName);
        struct stat st;
        if (stat(sFile.c_str(), &st) != 0)
            return 0;
        return static_cast<long>(st.st_size);
    }

    long Platform::FileLength(FILE* pFile)
    {
        if (!pFile)
            return 0;
        struct stat st;
        if (fstat(fileno(pFile), &st) != 0)
            return 0;
        return static_cast<long>(st.st_size);
    }

    void Platform::FindFileInDir(tWStringList& alstStrings, tWString asDir, tWString asMask)
    {
        tString sDir = cString::To8Char(asDir);
        tString sMask = cString::To8Char(asMask);
        for (size_t i = 0; i < sDir.size(); ++i)
        {
            if (sDir[i] == '\\')
                sDir[i] = '/';
        }

        DIR* pDir = opendir(sDir.c_str());
        if (!pDir)
            return;

        if (!sDir.empty() && sDir[sDir.size() - 1] != '/')
            sDir += "/";

        struct dirent* pEntry = NULL;
        while ((pEntry = readdir(pDir)) != NULL)
        {
            if (pEntry->d_name[0] == '.' &&
                (pEntry->d_name[1] == '\0' || (pEntry->d_name[1] == '.' && pEntry->d_name[2] == '\0')))
            {
                continue;
            }

            if (!sMask.empty() && !WildcardMatchCaseInsensitive(sMask.c_str(), pEntry->d_name))
                continue;

            tString sFullPath = sDir + pEntry->d_name;
            struct stat st;
            if (stat(sFullPath.c_str(), &st) == 0 && S_ISDIR(st.st_mode))
                continue;

            alstStrings.push_back(cString::To16Char(pEntry->d_name));
        }

        closedir(pDir);
    }

} // namespace hpl

#endif
