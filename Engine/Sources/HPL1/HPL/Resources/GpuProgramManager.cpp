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
#include "Resources/GpuProgramManager.h"
#include "Resources/FileSearcher.h"
#include "System/String.h"
#include "System/LowLevelSystem.h"
#include "Graphics/LowLevelGraphics.h"
#include "Graphics/GPUProgram.h"


#include <fstream>

namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cGpuProgramManager::cGpuProgramManager(cFileSearcher *apFileSearcher,iLowLevelGraphics *apLowLevelGraphics,
		iLowLevelResources *apLowLevelResources,iLowLevelSystem *apLowLevelSystem)
		: iResourceManager(apFileSearcher, apLowLevelResources,apLowLevelSystem)
	{
		mpLowLevelGraphics = apLowLevelGraphics;
	}

	cGpuProgramManager::~cGpuProgramManager()
	{
		DestroyAll();

		Log(" Done with Gpu programs\n");
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	/**
	 * Since further parameters are needed for the gpu prog this does not work...
	 * For now at least.
	 * \param asName
	 * \return
	 */
	iResourceBase* cGpuProgramManager::Create(const tString& asName)
	{
		return NULL;
	}

	//-----------------------------------------------------------------------

	iGpuProgram* cGpuProgramManager::CreateProgram(const tString& asName,const tString& asEntry,
													eGpuProgramType aType)
	{
		tString sPath;
		iGpuProgram* pProgram = static_cast<iGpuProgram*>(FindLoadedResource(asName, sPath));
		BeginLoad(asName);

		if (pProgram == NULL)
		{
			/* Material definitions in the original HPL1 data refer to .cg shader
			   names. Prefer the same-basename GLSL stage, but resolve that stage
			   through the registered resource directories first. The .cg path may
			   belong to the Steam data tree while its .vert/.frag companion was
			   staged elsewhere; merely replacing the extension on that path used
			   to miss the translated shader and silently select the unlit fallback. */
			const char* ext = (aType == eGpuProgramType_Vertex) ? ".vert" : ".frag";
			tString sShaderResourceName = asName;
			size_t dot = sShaderResourceName.find_last_of('.');
			if (dot != tString::npos)
				sShaderResourceName = sShaderResourceName.substr(0, dot) + ext;
			else
				sShaderResourceName += ext;

			tString sShaderPath = mpFileSearcher->GetFilePath(sShaderResourceName);
			// GetFilePath can return a stale/nonexistent entry if resource roots
			// have changed after the original .cg files were registered. Validate
			// each result immediately, then continue through the other roots.
			if (!sShaderPath.empty())
			{
				std::ifstream stageFile(sShaderPath.c_str(), std::ios::in | std::ios::binary);
				if (!stageFile.good()) sShaderPath.clear();
			}

			// Some material files include a directory while the HPL file searcher
			// indexes the leaf filename. Try the leaf before direct runtime paths.
			size_t slash = sShaderResourceName.find_last_of("/\\");
			tString leafName = (slash != tString::npos) ? sShaderResourceName.substr(slash + 1) : sShaderResourceName;
			if (sShaderPath.empty())
			{
				sShaderPath = mpFileSearcher->GetFilePath(leafName);
				if (!sShaderPath.empty())
				{
					std::ifstream stageFile(sShaderPath.c_str(), std::ios::in | std::ios::binary);
					if (!stageFile.good()) sShaderPath.clear();
				}
			}

			if (sShaderPath.empty())
			{
				const char* candidates[] = {
					"core/programs/", "programs/", "./core/programs/", "./programs/"
				};
				for (size_t i = 0; i < sizeof(candidates) / sizeof(candidates[0]); ++i)
				{
					tString candidate = tString(candidates[i]) + leafName;
					std::ifstream candidateFile(candidate.c_str(), std::ios::in | std::ios::binary);
					if (candidateFile.good()) { sShaderPath = candidate; break; }
				}
			}

			if (sShaderPath.empty() && !sPath.empty())
			{
				tString sAdjacentPath = sPath;
				size_t pathDot = sAdjacentPath.find_last_of('.');
				if (pathDot != tString::npos)
					sAdjacentPath = sAdjacentPath.substr(0, pathDot) + ext;
				std::ifstream adjacentFile(sAdjacentPath.c_str(), std::ios::in | std::ios::binary);
				if (adjacentFile.good()) sShaderPath = sAdjacentPath;
			}
			if (sShaderPath.empty())
			{
				/* A built-in texture-only shader is not an acceptable substitute for
                   HPL's lighting, bump, refraction, or ambient stages: it can make a
                   scene appear dark/unlit and can change the colour of transparent
                   objects. Fail explicitly so the missing resource is actionable. */
				Error("GLSL translated stage '%s' was not found (expected '%s').\n",
					asName.c_str(), sShaderResourceName.c_str());
				EndLoad();
				return NULL;
			}

			pProgram = mpLowLevelGraphics->CreateGpuProgram(asName, aType);
			if (pProgram == NULL || pProgram->CreateFromFile(sShaderPath, asEntry) == false)
			{
				Error("Couldn't create GLSL program '%s' from '%s'\n", asName.c_str(), sShaderPath.c_str());
				if (pProgram) hplDelete(pProgram);
				EndLoad();
				return NULL;
			}
			Log("GLSL stage loaded: %s -> %s\n", asName.c_str(), sShaderPath.c_str());
			AddResource(pProgram);
		}

		if (pProgram) pProgram->IncUserCount();
		else Error("Couldn't load program '%s'\n", asName.c_str());
		EndLoad();
		return pProgram;
	}

	//-----------------------------------------------------------------------

	void cGpuProgramManager::Unload(iResourceBase* apResource)
	{

	}
	//-----------------------------------------------------------------------

	void cGpuProgramManager::Destroy(iResourceBase* apResource)
	{
		apResource->DecUserCount();

		if(apResource->HasUsers()==false){
			RemoveResource(apResource);
			hplDelete(apResource);
		}
	}

	//-----------------------------------------------------------------------

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PRIVATE METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------


	//-----------------------------------------------------------------------
}
