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
#include "Implementation/SqScript.h"
#include "../../../PenumbraOverture/PenumbraOverture/StartupTrace.h"
#include "System/LowLevelSystem.h"
#include "System/String.h"
#include "Math/Math.h"
#include "Implementation/Platform.h"
#include <stdio.h>
#include <string>


#ifdef PENUMBRA_CMAKE_BUILD
namespace hpl {

    cSqScript::cSqScript(const tString& asName, asIScriptEngine* apScriptEngine,
        cScriptOutput* apScriptOutput, int alHandle)
        : iScript(asName), mpScriptEngine(apScriptEngine), mpScriptOutput(apScriptOutput),
        mpContext(NULL), mlHandle(alHandle)
    {
        mpContext = mpScriptEngine ? mpScriptEngine->CreateContext() : NULL;
        msModuleName = "Module_" + cString::ToString(cMath::RandRectl(0, 1000000)) +
            "_" + cString::ToString(mlHandle);
    }

    cSqScript::~cSqScript()
    {
        if (mpContext) { mpContext->Release(); mpContext = NULL; }
        if (mpScriptEngine) {
            asIScriptModule* module = mpScriptEngine->GetModule(msModuleName.c_str(), asGM_ONLY_IF_EXISTS);
            if (module) module->Discard();
        }
    }

    bool cSqScript::CreateFromFile(const tString& asFileName)
    {
        int length = 0;
        char* buffer = LoadCharBuffer(asFileName, length);
        if (!buffer) {
            Error("Couldn't load script '%s'!\n", asFileName.c_str());
            return false;
        }

        asIScriptModule* module = mpScriptEngine->GetModule(msModuleName.c_str(), asGM_ALWAYS_CREATE);
        if (!module || module->AddScriptSection("main", buffer, static_cast<size_t>(length)) < 0) {
            Error("Couldn't add script '%s'!\n", asFileName.c_str());
            hplDeleteArray(buffer);
            return false;
        }
        if (module->Build() < 0) {
            Error("Couldn't build script '%s'!\n", asFileName.c_str());
            Log("------- SCRIPT OUTPUT BEGIN --------------------------\n");
            if (mpScriptOutput) { mpScriptOutput->Display(); mpScriptOutput->Clear(); }
            Log("------- SCRIPT OUTPUT END ----------------------------\n");
            hplDeleteArray(buffer);
            return false;
        }
        if (mpScriptOutput) mpScriptOutput->Clear();
        hplDeleteArray(buffer);
        return true;
    }

    int cSqScript::GetFuncHandle(const tString& asFunc)
    {
        if (!mpScriptEngine) return -1;
        asIScriptModule* module = mpScriptEngine->GetModule(msModuleName.c_str(), asGM_ONLY_IF_EXISTS);
        if (!module) return -1;
        asIScriptFunction* function = module->GetFunctionByName(asFunc.c_str());
        return function ? function->GetId() : -1;
    }

    void cSqScript::AddArg(const tString& asArg) { (void)asArg; }

    bool cSqScript::Run(const tString& asFuncLine)
    {
        const bool traceStartupCommand = asFuncLine.find("OnInit") != std::string::npos ||
            asFuncLine.find("OnStart") != std::string::npos || asFuncLine.find("OnMapStart") != std::string::npos ||
            asFuncLine.find("OnMapLoad") != std::string::npos || asFuncLine.find("OnLoad") != std::string::npos ||
            asFuncLine.find("OnExit") != std::string::npos;
        if (traceStartupCommand) PenumbraStartupTrace("SCRIPT begin name='%s' command='%s'\n", GetName().c_str(), asFuncLine.c_str());
        if (!mpScriptEngine || !mpContext) {
            Error("Cannot run script command '%s': script engine/context is unavailable\n", asFuncLine.c_str());
            return false;
        }

        asIScriptModule* module = mpScriptEngine->GetModule(msModuleName.c_str(), asGM_ONLY_IF_EXISTS);
        if (!module) {
            Error("Cannot run script command '%s': module '%s' is unavailable\n",
                asFuncLine.c_str(), msModuleName.c_str());
            return false;
        }

        // The legacy Squirrel ExecuteString accepted bare calls such as OnStart().
        // AngelScript requires each expression statement to end with a semicolon.
        // Put the terminator on its own line so a trailing // comment in a dynamic
        // callback cannot swallow it; an extra empty statement is harmless when
        // the caller already supplied a semicolon.
        const std::string code = std::string("void __hpl_inline_exec__(){\n") +
            asFuncLine + "\n;\n}";

        asIScriptFunction* function = NULL;
        if (traceStartupCommand) PenumbraStartupTrace("SCRIPT CompileFunction begin name='%s'\n", GetName().c_str());
        const int compileResult = module->CompileFunction("inline", code.c_str(), 0, 0, &function);
        if (traceStartupCommand) PenumbraStartupTrace("SCRIPT CompileFunction returned result=%d function=%p\n", compileResult, static_cast<void*>(function));
        if (compileResult < 0 || !function) {
            Error("Couldn't compile script command '%s' in '%s' (CompileFunction returned %d)\n",
                asFuncLine.c_str(), GetName().c_str(), compileResult);
            if (mpScriptOutput) {
                Log("------- SCRIPT COMMAND OUTPUT BEGIN -------------------\n");
                mpScriptOutput->Display();
                mpScriptOutput->Clear();
                Log("------- SCRIPT COMMAND OUTPUT END ---------------------\n");
            }
            if (function) function->Release();
            return false;
        }

        const int prepareResult = mpContext->Prepare(function);
        if (prepareResult < 0) {
            Error("Couldn't prepare script command '%s' in '%s' (Prepare returned %d)\n",
                asFuncLine.c_str(), GetName().c_str(), prepareResult);
            function->Release();
            return false;
        }

        if (traceStartupCommand) PenumbraStartupTrace("SCRIPT Execute begin name='%s' command='%s'\n", GetName().c_str(), asFuncLine.c_str());
        const int executeResult = mpContext->Execute();
        if (traceStartupCommand) PenumbraStartupTrace("SCRIPT Execute returned result=%d name='%s' command='%s'\n", executeResult, GetName().c_str(), asFuncLine.c_str());
        if (executeResult != asEXECUTION_FINISHED) {
            if (executeResult == asEXECUTION_EXCEPTION) {
                int column = 0;
                const int line = mpContext->GetExceptionLineNumber(&column);
                asIScriptFunction* exceptionFunction = mpContext->GetExceptionFunction();
                Error("Script command '%s' in '%s' raised an exception: %s (line %d, column %d, function %s)\n",
                    asFuncLine.c_str(), GetName().c_str(), mpContext->GetExceptionString(), line, column,
                    exceptionFunction ? exceptionFunction->GetDeclaration() : "<unknown>");
            }
            else {
                Error("Script command '%s' in '%s' stopped with execution status %d\n",
                    asFuncLine.c_str(), GetName().c_str(), executeResult);
            }
            function->Release();
            return false;
        }

        function->Release();
        if (traceStartupCommand) PenumbraStartupTrace("SCRIPT complete name='%s' command='%s'\n", GetName().c_str(), asFuncLine.c_str());
        return true;
    }

    bool cSqScript::Run(int alHandle)
    {
        if (!mpScriptEngine || !mpContext || alHandle < 0) return false;
        asIScriptFunction* function = mpScriptEngine->GetFunctionById(alHandle);
        if (!function || mpContext->Prepare(function) < 0) return false;
        return mpContext->Execute() == asEXECUTION_FINISHED;
    }

    char* cSqScript::LoadCharBuffer(const tString& asFileName, int& alLength)
    {
        FILE* file = fopen(asFileName.c_str(), "rb");
        if (!file) return NULL;
        const int length = static_cast<int>(Platform::FileLength(file));
        if (length < 0) { fclose(file); return NULL; }
        alLength = length;
        char* buffer = hplNewArray(char, length + 1);
        if (!buffer) { fclose(file); return NULL; }
        const size_t bytesRead = fread(buffer, 1, static_cast<size_t>(length), file);
        fclose(file);
        if (bytesRead != static_cast<size_t>(length)) { hplDeleteArray(buffer); return NULL; }
        buffer[length] = '\0';
        return buffer;
    }

} // namespace hpl
#else
namespace hpl {

    //////////////////////////////////////////////////////////////////////////
    // CONSTRUCTORS
    //////////////////////////////////////////////////////////////////////////

    //-----------------------------------------------------------------------

    cSqScript::cSqScript(const tString& asName, asIScriptEngine* apScriptEngine,
        cScriptOutput* apScriptOutput, int alHandle)
        : iScript(asName)
    {
        mpScriptEngine = apScriptEngine;
        mpScriptOutput = apScriptOutput;
        mlHandle = alHandle;

        mpContext = mpScriptEngine->CreateContext();

        //Create a unique module name
        msModuleName = "Module_" + cString::ToString(cMath::RandRectl(0, 1000000)) +
            "_" + cString::ToString(mlHandle);

    }

    cSqScript::~cSqScript()
    {
        mpScriptEngine->Discard(msModuleName.c_str());
        mpContext->Release();
    }

    //-----------------------------------------------------------------------

    //////////////////////////////////////////////////////////////////////////
    // PUBLIC METHODS
    //////////////////////////////////////////////////////////////////////////

    //-----------------------------------------------------------------------

    bool cSqScript::CreateFromFile(const tString& asFileName)
    {
        int lLength;
        char* pCharBuffer = LoadCharBuffer(asFileName, lLength);
        if (pCharBuffer == NULL) {
            Error("Couldn't load script '%s'!\n", asFileName.c_str());
            return false;
        }

        if (mpScriptEngine->AddScriptSection(msModuleName.c_str(), "main", pCharBuffer, lLength) < 0)
        {
            Error("Couldn't add script '%s'!\n", asFileName.c_str());
            hplDeleteArray(pCharBuffer);
            return false;
        }

        if (mpScriptEngine->Build(msModuleName.c_str()) < 0)
        {
            Error("Couldn't build script '%s'!\n", asFileName.c_str());
            Log("------- SCRIPT OUTPUT BEGIN --------------------------\n");
            mpScriptOutput->Display();
            mpScriptOutput->Clear();
            Log("------- SCRIPT OUTPUT END ----------------------------\n");



            hplDeleteArray(pCharBuffer);
            return false;
        }
        mpScriptOutput->Clear();

        hplDeleteArray(pCharBuffer);
        return true;
    }

    //-----------------------------------------------------------------------

    int cSqScript::GetFuncHandle(const tString& asFunc)
    {
        return mpScriptEngine->GetFunctionIDByName(msModuleName.c_str(), asFunc.c_str());
    }

    //-----------------------------------------------------------------------

    void cSqScript::AddArg(const tString& asArg)
    {

    }

    //-----------------------------------------------------------------------

    bool cSqScript::Run(const tString& asFuncLine)
    {
        mpScriptEngine->ExecuteString(msModuleName.c_str(), asFuncLine.c_str());

        return true;
    }

    //-----------------------------------------------------------------------

    bool cSqScript::Run(int alHandle)
    {
        mpContext->Prepare(alHandle);

        /* Set all the args here */

        mpContext->Execute();

        return true;
    }

    //-----------------------------------------------------------------------

    //////////////////////////////////////////////////////////////////////////
    // PRIVATE METHODS
    //////////////////////////////////////////////////////////////////////////

    //-----------------------------------------------------------------------

    char* cSqScript::LoadCharBuffer(const tString& asFileName, int& alLength)
    {
        FILE* pFile = fopen(asFileName.c_str(), "rb");
        if (pFile == NULL) {
            return NULL;
        }

        int lLength = (int)Platform::FileLength(pFile);
        alLength = lLength;

        char* pBuffer = hplNewArray(char, lLength);
        fread(pBuffer, lLength, 1, pFile);

        fclose(pFile);

        return pBuffer;
    }

    //-----------------------------------------------------------------------

    //////////////////////////////////////////////////////////////////////////
    // STATIC PRIVATE METHODS
    //////////////////////////////////////////////////////////////////////////

    //-----------------------------------------------------------------------

    //-----------------------------------------------------------------------

}

#endif /* PENUMBRA_CMAKE_BUILD */
