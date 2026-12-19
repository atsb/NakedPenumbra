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
#ifdef WIN32
#ifndef PENUMBRA_CMAKE_BUILD
#pragma comment(lib, "OpenGL32.lib")
#pragma comment(lib, "GLu32.lib")
#pragma comment(lib, "SDL3_ttf.lib")
#endif
#endif

#include <assert.h>
#include <stdlib.h>

#include "Graphics/FontData.h"
#include "Implementation/LowLevelGraphicsSDL.h"
#include "Implementation/SDLBitmap2D.h"
#include "Implementation/SDLFontData.h"
#include "Implementation/SDLTexture.h"
#include "Implementation/GLSLProgram.h"
#include "System/LowLevelSystem.h"
#include "Implementation/VertexBufferOGL.h"
#include "Implementation/VertexBufferVBO.h"

#include "Implementation/OcclusionQueryOGL.h"

namespace hpl {

namespace {

// SDL 1.2 applied this curve to the display gamma ramp after the complete
// frame had been rendered. SDL3 no longer exposes that API, so reproduce the
// same display-level operation once, at the very end of the back buffer.
static GLuint gDisplayGammaProgram = 0;
static GLuint gDisplayGammaTexture = 0;
static int gDisplayGammaTextureWidth = 0;
static int gDisplayGammaTextureHeight = 0;
static GLint gDisplayGammaSamplerLocation = -1;
static GLint gDisplayGammaValueLocation = -1;
static bool gDisplayGammaFailed = false;

static GLuint CompileDisplayGammaStage(GLenum stage, const char* source)
{
    GLuint shader = glCreateShader(stage);
    if (!shader) return 0;
    glShaderSource(shader, 1, &source, NULL);
    glCompileShader(shader);
    GLint compiled = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (compiled != GL_TRUE)
    {
        char logBuffer[2048];
        GLsizei written = 0;
        logBuffer[0] = '\0';
        glGetShaderInfoLog(shader, (GLsizei)sizeof(logBuffer), &written, logBuffer);
        Log("Display-gamma GLSL compile failed: %s\n", logBuffer);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

static bool EnsureDisplayGammaProgram()
{
    if (gDisplayGammaProgram) return true;
    if (gDisplayGammaFailed) return false;

    const char* vertexSource =
        "#version 120\n"
        "varying vec2 uv;\n"
        "void main(){ gl_Position=gl_Vertex; uv=gl_MultiTexCoord0.xy; }\n";
    const char* fragmentSource =
        "#version 120\n"
        "uniform sampler2D frameTexture; uniform float gammaValue;\n"
        "varying vec2 uv;\n"
        "void main(){ vec4 c=texture2D(frameTexture,uv); "
        "if(gammaValue<=0.0) c.rgb=vec3(0.0); "
        "else c.rgb=pow(max(c.rgb,vec3(0.0)),vec3(1.0/gammaValue)); "
        "gl_FragColor=c; }\n";

    GLuint vertexShader = CompileDisplayGammaStage(GL_VERTEX_SHADER, vertexSource);
    GLuint fragmentShader = CompileDisplayGammaStage(GL_FRAGMENT_SHADER, fragmentSource);
    if (!vertexShader || !fragmentShader)
    {
        if (vertexShader) glDeleteShader(vertexShader);
        if (fragmentShader) glDeleteShader(fragmentShader);
        gDisplayGammaFailed = true;
        return false;
    }

    GLuint program = glCreateProgram();
    if (!program)
    {
        glDeleteShader(vertexShader);
        glDeleteShader(fragmentShader);
        gDisplayGammaFailed = true;
        return false;
    }
    glAttachShader(program, vertexShader);
    glAttachShader(program, fragmentShader);
    glLinkProgram(program);
    GLint linked = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    glDeleteShader(vertexShader);
    glDeleteShader(fragmentShader);
    if (linked != GL_TRUE)
    {
        char logBuffer[2048];
        GLsizei written = 0;
        logBuffer[0] = '\0';
        glGetProgramInfoLog(program, (GLsizei)sizeof(logBuffer), &written, logBuffer);
        Log("Display-gamma GLSL link failed: %s\n", logBuffer);
        glDeleteProgram(program);
        gDisplayGammaFailed = true;
        return false;
    }

    gDisplayGammaProgram = program;
    gDisplayGammaSamplerLocation = glGetUniformLocation(program, "frameTexture");
    gDisplayGammaValueLocation = glGetUniformLocation(program, "gammaValue");
    return true;
}

static void ApplyDisplayGamma(float gamma, int width, int height)
{
    if (width <= 0 || height <= 0 ||
        (gamma > 0.9999f && gamma < 1.0001f)) return;
    if (!EnsureDisplayGammaProgram()) return;

    GLint oldProgram = 0;
    GLint oldActiveTexture = GL_TEXTURE0;
    GLint oldTexture0Binding = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &oldProgram);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &oldActiveTexture);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &oldTexture0Binding);
    glActiveTexture((GLenum)oldActiveTexture);

    glPushAttrib(GL_ALL_ATTRIB_BITS);
    glActiveTexture(GL_TEXTURE0);
    if (!gDisplayGammaTexture)
        glGenTextures(1, &gDisplayGammaTexture);
    glBindTexture(GL_TEXTURE_2D, gDisplayGammaTexture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    if (gDisplayGammaTextureWidth != width || gDisplayGammaTextureHeight != height)
    {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0,
                     GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        gDisplayGammaTextureWidth = width;
        gDisplayGammaTextureHeight = height;
    }

    // Apply the curve to the completed scene + UI image, matching SDL 1.2's
    // display gamma ramp instead of gamma-correcting each material separately.
    glReadBuffer(GL_BACK);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, width, height);
    glDrawBuffer(GL_BACK);
    glViewport(0, 0, width, height);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_ALPHA_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_FOG);

    glUseProgram(gDisplayGammaProgram);
    if (gDisplayGammaSamplerLocation >= 0) glUniform1i(gDisplayGammaSamplerLocation, 0);
    if (gDisplayGammaValueLocation >= 0) glUniform1f(gDisplayGammaValueLocation, gamma);
    glBegin(GL_QUADS);
        glTexCoord2f(0.0f, 0.0f); glVertex2f(-1.0f, -1.0f);
        glTexCoord2f(1.0f, 0.0f); glVertex2f( 1.0f, -1.0f);
        glTexCoord2f(1.0f, 1.0f); glVertex2f( 1.0f,  1.0f);
        glTexCoord2f(0.0f, 1.0f); glVertex2f(-1.0f,  1.0f);
    glEnd();

    glPopAttrib();
    // The attribute stack restores the previously active unit's state, but
    // restore unit zero's binding explicitly as the pass uses that unit.
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, (GLuint)oldTexture0Binding);
    glActiveTexture((GLenum)oldActiveTexture);
    glUseProgram((GLuint)oldProgram);
}

static void ShutdownDisplayGammaPass()
{
    if (gDisplayGammaTexture) glDeleteTextures(1, &gDisplayGammaTexture);
    if (gDisplayGammaProgram) glDeleteProgram(gDisplayGammaProgram);
    gDisplayGammaTexture = 0;
    gDisplayGammaProgram = 0;
    gDisplayGammaTextureWidth = 0;
    gDisplayGammaTextureHeight = 0;
    gDisplayGammaSamplerLocation = -1;
    gDisplayGammaValueLocation = -1;
    gDisplayGammaFailed = false;
}

} // anonymous namespace

	//////////////////////////////////////////////////////////////////////////
	// GLOBAL FUNCTIONS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	GLenum ColorFormatToGL(eColorDataFormat aFormat)
	{
		switch(aFormat)
		{
		case eColorDataFormat_RGB:		return GL_RGB;
		case eColorDataFormat_RGBA:		return GL_RGBA;
		case eColorDataFormat_ALPHA:	return GL_ALPHA;
		case eColorDataFormat_BGR:		return GL_BGR_EXT;
		case eColorDataFormat_BGRA:		return GL_BGRA_EXT;
		};

		return 0;
	}

	//-------------------------------------------------

	GLenum TextureTargetToGL(eTextureTarget aTarget)
	{
		switch(aTarget)
		{
		case eTextureTarget_1D:		return GL_TEXTURE_1D;
		case eTextureTarget_2D:		return GL_TEXTURE_2D;
		case eTextureTarget_Rect:	return GL_TEXTURE_RECTANGLE_ARB;
		case eTextureTarget_CubeMap:	return GL_TEXTURE_CUBE_MAP_ARB;
		case eTextureTarget_3D:		return GL_TEXTURE_3D;
		}
		return 0;
	}


	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cLowLevelGraphicsSDL::cLowLevelGraphicsSDL()
	{
		mlBatchArraySize = 20000;
		mlVertexCount = 0;
		mlIndexCount =0;
		mlMultisampling =0;

		mvVirtualSize.x = 800;
		mvVirtualSize.y = 600;


		mpWindow = NULL;
		mSDLGLContext = NULL;
		mbMouseGrabDesired = false;
		mbFullscreenActive = false;
		mlSelectedWidth = 800;
		mlSelectedHeight = 600;
		mlWindowedWidth = 800;
		mlWindowedHeight = 600;

		mpPixelFormat = hplNew(cSDLPixelFormat, () );

		mpRenderTarget=NULL;

		for(int i=0;i<MAX_TEXTUREUNITS;i++)
			mpCurrentTexture[i] = NULL;

		mbClearColor = true;
		mbClearDepth = true;
		mbClearStencil = false;

		//Create the batch arrays:
		mlBatchStride = 13;
		//3 Pos floats, 4 color floats, 3 Tex coord floats .
		mpVertexArray = (float*)hplMalloc(sizeof(float) * mlBatchStride * mlBatchArraySize);
		mpIndexArray = (unsigned int*)hplMalloc(sizeof(unsigned int) * mlBatchArraySize); //Index is one int.

		for(int i=0;i<MAX_TEXTUREUNITS;i++)
		{
			mpTexCoordArray[i] = (float*)hplMalloc(sizeof(float) * 3 * mlBatchArraySize);
			mbTexCoordArrayActive[i] = false;
			mlTexCoordArrayCount[i]=0;
		}

		// SDL_ttf 3 is initialized by the graphics backend after SDL itself.
		if (!TTF_Init())
			Log("SDL3_ttf initialization failed: %s\n", SDL_GetError());
	}

	//-----------------------------------------------------------------------

	cLowLevelGraphicsSDL::~cLowLevelGraphicsSDL()
	{
		//#ifdef WIN32
		//	if(mhKeyTrapper) FreeLibrary(mhKeyTrapper);
		//#endif



		hplFree(mpVertexArray);
		hplFree(mpIndexArray);
		for(int i=0;i<MAX_TEXTUREUNITS;i++)	hplFree(mpTexCoordArray[i]);

		hplDelete(mpPixelFormat);

		// Delete renderer-owned GLSL resources while the OpenGL context is alive.
		ShutdownDisplayGammaPass();
		cGLSLProgram::ShutdownGLSL();
		TTF_Quit();
		if (mSDLGLContext) SDL_GL_DestroyContext(mSDLGLContext);
		if (mpWindow) SDL_DestroyWindow(mpWindow);
		mSDLGLContext = NULL;
		mpWindow = NULL;
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	bool cLowLevelGraphicsSDL::Init(int alWidth, int alHeight, int alBpp, int abFullscreen,
									int alMultisampling, const tString& asWindowCaption)
	{
		mvScreenSize.x = alWidth;
		mvScreenSize.y = alHeight;
		mlBpp = alBpp;

		mlMultisampling = alMultisampling;

		// Request OpenGL ES 3.0 on Android; desktop compatibility OpenGL 2.1 elsewhere.
#if defined(__ANDROID__) || defined(HPL_USE_GLES)
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#else
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
#endif
		//Set some GL Attributes
		SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER,1);

		SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
		SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
		SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
		SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);

		SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
		SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);

		// Multisampling
		if(mlMultisampling > 0)
		{
			if(!SDL_GL_SetAttribute( SDL_GL_MULTISAMPLEBUFFERS, 1))
			{
				Error("Multisample buffers not supported!\n");
			}
			else
			{
				if(!SDL_GL_SetAttribute( SDL_GL_MULTISAMPLESAMPLES, mlMultisampling))
				{
					Error("Couldn't set multisampling samples to %d\n",mlMultisampling);
				}
			}
		}

		// SDL3's SDL_WINDOW_FULLSCREEN means borderless desktop fullscreen by
		// default; it does not switch to the requested width/height. Create the
		// window first, select the requested display mode explicitly, and only
		// then enter fullscreen. Otherwise a 1920x1080 request can render into a
		// smaller stored viewport on a 4K desktop, which also constrains the
		// engine's virtual mouse to a small part of the screen.
#if defined(__ANDROID__)
		SDL_WindowFlags windowFlags = SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN | SDL_WINDOW_RESIZABLE;
		Log(" Android GLES3 window creation (requested %d x %d - %d bpp)\n", alWidth, alHeight, alBpp);
		mpWindow = SDL_CreateWindow(asWindowCaption.c_str(), alWidth, alHeight, windowFlags);
		if (mpWindow == NULL)
		{
			FatalError("Unable to initialize Android display: %s\n", SDL_GetError());
			return false;
		}
		mlSelectedWidth = alWidth;
		mlSelectedHeight = alHeight;
		mlWindowedWidth = alWidth;
		mlWindowedHeight = alHeight;
		mbFullscreenActive = true;
#else
		SDL_WindowFlags windowFlags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE;

		Log(" Setting video mode: %d x %d - %d bpp\n", alWidth, alHeight, alBpp);
		mpWindow = SDL_CreateWindow(asWindowCaption.c_str(), alWidth, alHeight, windowFlags);
		if (mpWindow == NULL)
		{
			Error("Could not create the requested display window; trying 640x480.\n");
			mvScreenSize = cVector2l(640, 480);
			alWidth = 640;
			alHeight = 480;
			mpWindow = SDL_CreateWindow(asWindowCaption.c_str(), (int)mvScreenSize.x,
				(int)mvScreenSize.y, windowFlags);
			if (mpWindow == NULL)
			{
				FatalError("Unable to initialize display: %s\n", SDL_GetError());
				return false;
			}
		}

		// Remember the selected pixel resolution independently of the currently
		// active drawable. Alt+Enter uses these values when choosing an exclusive
		// fullscreen mode, while windowed sizes are stored in SDL logical units.
		mlSelectedWidth = alWidth;
		mlSelectedHeight = alHeight;
		int initialLogicalW = 0, initialLogicalH = 0;
		int initialPixelW = 0, initialPixelH = 0;
		if (SDL_GetWindowSize(mpWindow, &initialLogicalW, &initialLogicalH) &&
			SDL_GetWindowSizeInPixels(mpWindow, &initialPixelW, &initialPixelH) &&
			initialLogicalW > 0 && initialLogicalH > 0 && initialPixelW > 0 && initialPixelH > 0)
		{
			mlWindowedWidth = (initialLogicalW * alWidth + initialPixelW / 2) / initialPixelW;
			mlWindowedHeight = (initialLogicalH * alHeight + initialPixelH / 2) / initialPixelH;
		}
		else
		{
			mlWindowedWidth = alWidth;
			mlWindowedHeight = alHeight;
		}
		if (mlWindowedWidth < 320) mlWindowedWidth = 320;
		if (mlWindowedHeight < 200) mlWindowedHeight = 200;

		bool fullscreenEntered = false;
		if (abFullscreen)
		{
			SDL_DisplayID displayID = SDL_GetDisplayForWindow(mpWindow);
			if (displayID == 0) displayID = SDL_GetPrimaryDisplay();

			int modeCount = 0;
			SDL_DisplayMode **availableModes = SDL_GetFullscreenDisplayModes(displayID, &modeCount);
			const SDL_DisplayMode *requestedMode = NULL;
			for (int i = 0; availableModes && i < modeCount; ++i)
			{
				const SDL_DisplayMode *mode = availableModes[i];
				if (mode && mode->w == alWidth && mode->h == alHeight)
				{
					requestedMode = mode;
					break;
				}
			}

			// Only use fullscreen when SDL can actually apply the requested mode.
			// SDL3's NULL fullscreen mode means desktop-sized borderless fullscreen,
			// which would desynchronise the selected resolution from the GL drawable.
			if (requestedMode != NULL && SDL_SetWindowFullscreenMode(mpWindow, requestedMode))
			{
				if (SDL_SetWindowFullscreen(mpWindow, true))
				{
					if (SDL_SyncWindow(mpWindow))
					{
						int modeWindowW = 0, modeWindowH = 0;
						int modePixelW = 0, modePixelH = 0;
						const bool gotModeWindow = SDL_GetWindowSize(mpWindow, &modeWindowW, &modeWindowH);
						const bool gotModePixels = SDL_GetWindowSizeInPixels(mpWindow, &modePixelW, &modePixelH);
						// SDL3 logical window coordinates can differ from physical drawable
						// pixels on high-DPI displays. The chosen display mode is correct if
						// the actual OpenGL drawable matches the requested resolution; mouse
						// coordinates are scaled separately from logical window coordinates.
						fullscreenEntered = gotModeWindow && gotModePixels &&
							modeWindowW > 0 && modeWindowH > 0 &&
							modePixelW == alWidth && modePixelH == alHeight;
						if (!fullscreenEntered)
							Log("SDL3 fullscreen returned window %dx%d / drawable %dx%d for requested drawable %dx%d; using a corrected windowed mode.\n",
								modeWindowW, modeWindowH, modePixelW, modePixelH, alWidth, alHeight);
					}
					else
						Log("SDL3 could not synchronise fullscreen mode: %s\n", SDL_GetError());
				}
				else
					Log("SDL3 could not enter exclusive fullscreen: %s\n", SDL_GetError());
			}
			else
			{
				Log("Requested fullscreen mode %dx%d is unavailable; preserving the selected resolution in windowed mode.\n",
					alWidth, alHeight);
			}

			if (availableModes) SDL_free(availableModes);
		}

		mbFullscreenActive = fullscreenEntered;
		if (!fullscreenEntered)
		{
			// If exclusive fullscreen could not provide an exact pixel-sized
			// drawable, do not silently switch to desktop fullscreen. A centered
			// window keeps the user's selected resolution and framebuffer aligned.
			if ((SDL_GetWindowFlags(mpWindow) & SDL_WINDOW_FULLSCREEN) != 0)
				SDL_SetWindowFullscreen(mpWindow, false);
			SDL_SetWindowFullscreenMode(mpWindow, NULL);
			if (!SDL_SetWindowSize(mpWindow, alWidth, alHeight))
				Log("SDL3 could not apply requested window size %dx%d: %s\n", alWidth, alHeight, SDL_GetError());
			SDL_SetWindowPosition(mpWindow, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
			SDL_SyncWindow(mpWindow);

			// If Windows DPI scaling makes the initial window's drawable larger or
			// smaller than the selected resolution, calibrate the logical window
			// size against the actual pixel size. Retry a few times because native
			// window size changes are asynchronous on some SDL3 backends.
			for (int attempt = 0; attempt < 3; ++attempt)
			{
				int logicalW = 0, logicalH = 0, pixelW = 0, pixelH = 0;
				if (!SDL_GetWindowSize(mpWindow, &logicalW, &logicalH) ||
					!SDL_GetWindowSizeInPixels(mpWindow, &pixelW, &pixelH) ||
					logicalW <= 0 || logicalH <= 0 || pixelW <= 0 || pixelH <= 0 ||
					(pixelW == alWidth && pixelH == alHeight))
					break;

				int correctedW = (logicalW * alWidth + pixelW / 2) / pixelW;
				int correctedH = (logicalH * alHeight + pixelH / 2) / pixelH;
				if (correctedW < 1) correctedW = 1;
				if (correctedH < 1) correctedH = 1;
				if (correctedW == logicalW && correctedH == logicalH) break;
				if (!SDL_SetWindowSize(mpWindow, correctedW, correctedH))
					break;
				SDL_SyncWindow(mpWindow);
			}
			int finalWindowedW = 0, finalWindowedH = 0;
			if (SDL_GetWindowSize(mpWindow, &finalWindowedW, &finalWindowedH) &&
				finalWindowedW > 0 && finalWindowedH > 0)
			{
				mlWindowedWidth = finalWindowedW;
				mlWindowedHeight = finalWindowedH;
			}
		}
#endif

		// Store the effective drawable size, not merely the requested mode.
		// This also keeps rendering and mouse scaling correct if the display
		// falls back to a corrected windowed size or uses a different pixel density.
		int windowWidth = 0, windowHeight = 0;
		int drawableWidth = 0, drawableHeight = 0;
		const bool gotWindowSize = SDL_GetWindowSize(mpWindow, &windowWidth, &windowHeight);
		const bool gotDrawableSize = SDL_GetWindowSizeInPixels(mpWindow, &drawableWidth, &drawableHeight);
		if (gotDrawableSize && drawableWidth > 0 && drawableHeight > 0)
			mvScreenSize = cVector2l(drawableWidth, drawableHeight);
		else if (gotWindowSize && windowWidth > 0 && windowHeight > 0)
			mvScreenSize = cVector2l(windowWidth, windowHeight);
		Log(" Effective SDL3 window size: %dx%d; drawable: %dx%d (requested: %dx%d)\n",
			windowWidth, windowHeight, (int)mvScreenSize.x, (int)mvScreenSize.y, alWidth, alHeight);
		if (drawableWidth > 0 && drawableHeight > 0 &&
			(drawableWidth != alWidth || drawableHeight != alHeight))
			Warning("SDL3 drawable is %dx%d instead of selected %dx%d; OpenGL viewport will follow the actual drawable.\n",
				drawableWidth, drawableHeight, alWidth, alHeight);
		if (windowWidth != drawableWidth || windowHeight != drawableHeight)
			Log("SDL3 logical window size differs from drawable size; input coordinates will be scaled between these spaces.\n");

		mSDLGLContext = SDL_GL_CreateContext(mpWindow);
		if (mSDLGLContext == NULL)
		{
			FatalError("Unable to create OpenGL context: %s\n", SDL_GetError());
			SDL_DestroyWindow(mpWindow);
			mpWindow = NULL;
			return false;
		}

		// The native pixel size may settle only once SDL has created the GL
		// context. Refresh immediately so SetupGL's viewport and subsequent
		// screen-sized render targets use the actual selected drawable.
		RefreshScreenSize();

		Log(" Init Glee...");
		if(GLeeInit())
		{
			Log("OK\n");
		}
		else
		{
			Log("ERROR!\n");
			Error(" Couldn't init glee!\n");
		}


		//Check Multisample properties
		CheckMultisampleCaps();

		//Turn off cursor as default
		ShowCursor(false);

		//Gamma
		mfGammaCorrection = 1.0f;
		// SDL3 intentionally removed display gamma-ramp APIs. Keep the requested
		// value for callers; a renderer post-process can implement gamma later.

		//GL
		Log(" Setting up OpenGL\n");
		SetupGL();

		//Set the clear color
		SDL_GL_SwapWindow(mpWindow);

		return true;
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::CheckMultisampleCaps()
	{

	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetupGL()
	{
		//Inits GL stuff. Set the viewport explicitly: SDL3 can enter an
		//exclusive fullscreen mode after the window is created, and OpenGL's
		//viewport does not automatically track the new drawable dimensions.
		glViewport(0, 0, (GLsizei)mvScreenSize.x, (GLsizei)mvScreenSize.y);
		//Set Shade model and clear color.
		glShadeModel(GL_SMOOTH);
		glClearColor(0.0f, 0.0f, 0.0f, 0.0f);

		//Depth Test setup
		glClearDepth(1.0f);//VAlues buffer is cleared with
		glEnable(GL_DEPTH_TEST); //enable depth testing
		glDepthFunc(GL_LEQUAL); //function to do depth test with
		glDisable(GL_ALPHA_TEST);

		//Set best perspective correction
		glHint(GL_PERSPECTIVE_CORRECTION_HINT, GL_NICEST);

		//int lStencilBits=-1;
		//glGetIntegerv(GL_STENCIL_BITS,&lStencilBits);
		//Log(" Stencil bits: %d\n",lStencilBits);

		//Stencil setup
		glClearStencil(0);

		//Clear the screen
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

		glMatrixMode(GL_MODELVIEW);
		glLoadIdentity();
		glMatrixMode(GL_PROJECTION);
		glLoadIdentity();

		//glTexEnvi(GL_TEXTURE_ENV,GL_TEXTURE_ENV_MODE,GL_REPLACE);

		/////  BEGIN BATCH ARRAY STUFF ///////////////

		//Enable all the vertex arrays that are used:
		glEnableClientState(GL_VERTEX_ARRAY ); //The positions
		glEnableClientState(GL_COLOR_ARRAY ); //The color
		glEnableClientState(GL_TEXTURE_COORD_ARRAY); //Tex coords
		glDisableClientState(GL_NORMAL_ARRAY);
		//Disable the once not used.
		glDisableClientState(GL_INDEX_ARRAY); //color index
		glDisableClientState(GL_EDGE_FLAG_ARRAY);

		///// END BATCH ARRAY STUFF ///////////////

		//Show some info
		Log("  Max texture image units: %d\n",GetCaps(eGraphicCaps_MaxTextureImageUnits));
		Log("  Max texture coord units: %d\n",GetCaps(eGraphicCaps_MaxTextureCoordUnits));
		Log("  Two sided stencil: %d\n",GetCaps(eGraphicCaps_TwoSideStencil));
		Log("  Vertex Buffer Object: %d\n",GetCaps(eGraphicCaps_VertexBufferObject));

		Log("  Anisotropic filtering: %d\n",GetCaps(eGraphicCaps_AnisotropicFiltering));
		if(GetCaps(eGraphicCaps_AnisotropicFiltering))
			Log("  Max Anisotropic degree: %d\n",GetCaps(eGraphicCaps_MaxAnisotropicFiltering));

		Log("  Multisampling: %d\n",GetCaps(eGraphicCaps_Multisampling));

		Log("  Vertex Program: %d\n",GetCaps(eGraphicCaps_GL_VertexProgram));
		Log("  Fragment Program: %d\n",GetCaps(eGraphicCaps_GL_FragmentProgram));

		Log("  NV Register Combiners: %d\n",GetCaps(eGraphicCaps_GL_NVRegisterCombiners));
		Log("  NV Register Combiners Stages: %d\n",GetCaps(eGraphicCaps_GL_NVRegisterCombiners_MaxStages));

		Log("  ATI Fragment Shader: %d\n",GetCaps(eGraphicCaps_GL_ATIFragmentShader));
	}
	//-----------------------------------------------------------------------

	int cLowLevelGraphicsSDL::GetCaps(eGraphicCaps aType)
	{
		switch(aType)
		{
		//Texture Rectangle
		case eGraphicCaps_TextureTargetRectangle:
			{
				return 1;//GLEE_ARB_texture_rectangle?1:0;
			}


		//Vertex Buffer Object
		case eGraphicCaps_VertexBufferObject:
			{
				return GLEE_ARB_vertex_buffer_object?1:0;
			}

		//Two Sided Stencil
		case eGraphicCaps_TwoSideStencil:
			{
				//DEBUG:
				//return 0;

				if(GLEE_EXT_stencil_two_side) return 1;
				else if(GLEE_ATI_separate_stencil) return 1;
				else return 0;
			}

		//Max Texture Image Units
		case eGraphicCaps_MaxTextureImageUnits:
			{
				//DEBUG:
				//return 2;

				int lUnits;
				glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS_ARB,(GLint *)&lUnits);
				return lUnits;
			}

		//Max Texture Coord Units
		case eGraphicCaps_MaxTextureCoordUnits:
			{
				int lUnits;
				glGetIntegerv(GL_MAX_TEXTURE_COORDS_ARB,(GLint *)&lUnits);
				return lUnits;
			}
		//Texture Anisotropy
		case eGraphicCaps_AnisotropicFiltering:
			{
				if(GLEE_EXT_texture_filter_anisotropic) return 1;
				else return 0;
			}

		//Texture Anisotropy
		case eGraphicCaps_MaxAnisotropicFiltering:
			{
				if(!GLEE_EXT_texture_filter_anisotropic) return 0;

				float fMax;
				glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT,&fMax);
				return (int)fMax;
			}

		//Multisampling
		case eGraphicCaps_Multisampling:
			{
				if(GLEE_ARB_multisample) return 1;
				return 0;
			}


		//GL Vertex program
		case eGraphicCaps_GL_VertexProgram:
			{
				//Debbug:
				//return 0;

				if(GLEE_VERSION_2_0) return 1;
				else return 0;
			}

		//GL Fragment program
		case eGraphicCaps_GL_FragmentProgram:
			{
				//Debbug:
				//return 0;

				if(GLEE_VERSION_2_0) return 1;
				else return 0;
			}

		//GL NV register combiners
		case eGraphicCaps_GL_NVRegisterCombiners:
			{
				if(GLEE_NV_register_combiners) return 1;
				else return 0;
			}

		//GL NV register combiners Max stages
		case eGraphicCaps_GL_NVRegisterCombiners_MaxStages:
			{
				int lStages;
				glGetIntegerv(GL_MAX_GENERAL_COMBINERS_NV,(GLint *)&lStages);
				return lStages;
			}

		//GL ATI Fragment Shader
		case eGraphicCaps_GL_ATIFragmentShader:
			{
				if(GLEE_ATI_fragment_shader) return 1;
				else return 0;
			}
		}

		return 0;
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetMouseGrab(bool abGrab)
	{
		const bool changed = (mbMouseGrabDesired != abGrab);
		mbMouseGrabDesired = abGrab;
		// Keep the desired mode even if input is initialized before the window.
		// The next frame's SynchronizeMouseGrab() applies it once a window exists.
		if (mpWindow == NULL) return;
		ApplyMouseGrabState(changed && !abGrab);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SynchronizeMouseGrab()
	{
		// SDL3 can defer relative mode while focus is changing (e.g. opening the
		// pause menu after Escape). Re-assert the requested state on input frames,
		// but never warp the cursor here; only the actual mode transition may warp.
		ApplyMouseGrabState(false);
	}

	//-----------------------------------------------------------------------

	bool cLowLevelGraphicsSDL::ToggleFullscreen()
	{
		if (!mpWindow) return false;

		const bool currentlyFullscreen =
			(SDL_GetWindowFlags(mpWindow) & SDL_WINDOW_FULLSCREEN) != 0;

		if (currentlyFullscreen)
		{
			// Capture the current windowed dimensions only when we have a valid
			// windowed size; don't accidentally save the fullscreen desktop size.
			if (!SDL_SetWindowFullscreen(mpWindow, false))
			{
				Log("Alt+Enter: could not leave fullscreen: %s\n", SDL_GetError());
				return false;
			}
			SDL_SetWindowFullscreenMode(mpWindow, NULL);
			if (!SDL_SetWindowSize(mpWindow, mlWindowedWidth, mlWindowedHeight))
				Log("Alt+Enter: could not restore windowed size %dx%d: %s\n",
					mlWindowedWidth, mlWindowedHeight, SDL_GetError());
			SDL_SetWindowPosition(mpWindow, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
			if (!SDL_SyncWindow(mpWindow))
				Log("Alt+Enter: could not synchronise windowed mode: %s\n", SDL_GetError());
			mbFullscreenActive = false;
		}
		else
		{
			int currentW = 0, currentH = 0;
			if (SDL_GetWindowSize(mpWindow, &currentW, &currentH) && currentW > 0 && currentH > 0)
			{
				mlWindowedWidth = currentW;
				mlWindowedHeight = currentH;
			}

			SDL_DisplayID displayID = SDL_GetDisplayForWindow(mpWindow);
			if (displayID == 0) displayID = SDL_GetPrimaryDisplay();
			int modeCount = 0;
			SDL_DisplayMode **availableModes = SDL_GetFullscreenDisplayModes(displayID, &modeCount);
			const SDL_DisplayMode *requestedMode = NULL;
			for (int i = 0; availableModes && i < modeCount; ++i)
			{
				const SDL_DisplayMode *mode = availableModes[i];
				if (mode && mode->w == mlSelectedWidth && mode->h == mlSelectedHeight)
				{
					requestedMode = mode;
					break;
				}
			}

			bool entered = false;
			if (requestedMode && SDL_SetWindowFullscreenMode(mpWindow, requestedMode))
				entered = SDL_SetWindowFullscreen(mpWindow, true);

			// If the requested exclusive mode is unavailable, don't make Alt+Enter
			// a dead key: use SDL3 desktop fullscreen, then refresh to the actual
			// drawable size so the viewport stays aligned with the output.
			if (!entered)
			{
				SDL_SetWindowFullscreenMode(mpWindow, NULL);
				entered = SDL_SetWindowFullscreen(mpWindow, true);
			}
			if (availableModes) SDL_free(availableModes);
			if (!entered)
			{
				SDL_SetWindowFullscreenMode(mpWindow, NULL);
				Log("Alt+Enter: unable to enter fullscreen: %s\n", SDL_GetError());
				return false;
			}
			if (!SDL_SyncWindow(mpWindow))
				Log("Alt+Enter: could not synchronise fullscreen mode: %s\n", SDL_GetError());
			mbFullscreenActive = true;
		}

		RefreshScreenSize();
		if (mSDLGLContext && SDL_GL_MakeCurrent(mpWindow, mSDLGLContext))
		{
			glViewport(0, 0, (GLsizei)mvScreenSize.x, (GLsizei)mvScreenSize.y);
			// SDL may temporarily release mouse grab while changing display modes.
			// Reapply the existing desired state without changing menu/game policy.
			ApplyMouseGrabState(false);
		}
		Log("Alt+Enter: %s; window=%dx%d drawable=%dx%d\n",
			mbFullscreenActive ? "fullscreen" : "windowed",
			(int)GetWindowSize().x, (int)GetWindowSize().y,
			(int)mvScreenSize.x, (int)mvScreenSize.y);
		return true;
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::ApplyMouseGrabState(bool abWarpAfterUnlock)
	{
		if (mpWindow == NULL) return;

		if (mbMouseGrabDesired)
		{
			// Relative mode already confines the cursor for gameplay. Clear any
			// leftover absolute confinement only when repairing a partial mode.
			const bool mouseGrabbed = SDL_GetWindowMouseGrab(mpWindow);
			const bool relativeMode = SDL_GetWindowRelativeMouseMode(mpWindow);
			if (!mouseGrabbed || !relativeMode)
			{
				if (!SDL_SetWindowMouseRect(mpWindow, NULL))
					Log("SDL3 could not clear mouse confinement rectangle: %s\n", SDL_GetError());
			}

			// Relative mode needs a focused window on some backends. If it is not
			// focused yet, leave the requested state pending and retry next frame.
			if ((SDL_GetWindowFlags(mpWindow) & SDL_WINDOW_INPUT_FOCUS) != 0)
			{
				if (!mouseGrabbed && !SDL_SetWindowMouseGrab(mpWindow, true))
					Log("SDL3 could not grab the gameplay mouse: %s\n", SDL_GetError());
				if (!relativeMode && !SDL_SetWindowRelativeMouseMode(mpWindow, true))
					Log("SDL3 could not enable relative mouse mode: %s\n", SDL_GetError());
			}
		}
		else
		{
			const bool relativeMode = SDL_GetWindowRelativeMouseMode(mpWindow);
			const bool mouseGrabbed = SDL_GetWindowMouseGrab(mpWindow);

			// SDL3 documents warping before leaving relative mode when the caller
			// wants a predictable absolute cursor position. Doing it afterward can
			// race the platform's relative-mode recenter operation on ESC.
			if (abWarpAfterUnlock && (relativeMode || mouseGrabbed) &&
				SDL_GetMouseFocus() == mpWindow)
			{
				int width = 0, height = 0;
				if (SDL_GetWindowSize(mpWindow, &width, &height) && width > 0 && height > 0)
					SDL_WarpMouseInWindow(mpWindow, (float)width * 0.5f, (float)height * 0.5f);
			}

			if (relativeMode && !SDL_SetWindowRelativeMouseMode(mpWindow, false))
				Log("SDL3 could not disable relative mouse mode: %s\n", SDL_GetError());
			if (mouseGrabbed && !SDL_SetWindowMouseGrab(mpWindow, false))
				Log("SDL3 could not release the mouse grab: %s\n", SDL_GetError());
			// Clear confinement only during a mode transition/repair. Calling the
			// SDL setter every menu frame is unnecessary and can itself race cursor
			// updates on some Windows SDL3 backends.
			if (relativeMode || mouseGrabbed || abWarpAfterUnlock)
			{
				if (!SDL_SetWindowMouseRect(mpWindow, NULL))
					Log("SDL3 could not clear mouse confinement rectangle: %s\n", SDL_GetError());
			}
		}
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::ShowCursor(bool abX)
	{
		if (abX) SDL_ShowCursor();
		else SDL_HideCursor();
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetVsyncActive(bool abX)
	{
		if (!SDL_GL_SetSwapInterval(abX ? 1 : 0))
			Log("SDL3 could not change swap interval: %s\n", SDL_GetError());
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetMultisamplingActive(bool abX)
	{
		if(!GLEE_ARB_multisample || mlMultisampling<=0) return;

		if(abX)
			glEnable(GL_MULTISAMPLE_ARB);
		else
			glDisable(GL_MULTISAMPLE_ARB);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetGammaCorrection(float afX)
	{
		//if(mfGammaCorrection == afX) return;

		mfGammaCorrection = afX;
		// SDL3 removed the display gamma-ramp API. SwapBuffers applies the
		// equivalent transfer curve to the completed frame using GLSL.


	}

	float cLowLevelGraphicsSDL::GetGammaCorrection()
	{
		return mfGammaCorrection;
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetClipPlane(int alIdx, const cPlanef& aPlane)
	{
		mvClipPlanes[alIdx] = aPlane;

		double vPlane[4];
		vPlane[0] = aPlane.a;
		vPlane[1] = aPlane.b;
		vPlane[2] = aPlane.c;
		vPlane[3] = aPlane.d;
		glClipPlane(GL_CLIP_PLANE0 + alIdx,vPlane);
	}
	cPlanef cLowLevelGraphicsSDL::GetClipPlane(int alIdx, const cPlanef& aPlane)
	{
		return mvClipPlanes[alIdx];
	}
	void cLowLevelGraphicsSDL::SetClipPlaneActive(int alIdx, bool abX)
	{
		if(abX) glEnable(GL_CLIP_PLANE0 + alIdx);
		else	glDisable(GL_CLIP_PLANE0 + alIdx);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SaveScreenToBMP(const tString& asFile)
	{
		glFinish();

		cSDLBitmap2D *pBmp = hplNew( cSDLBitmap2D, (mpPixelFormat) );
		pBmp->Create(cVector2l(mvScreenSize.x,mvScreenSize.y),32);

		unsigned char *pDestPixels = (unsigned char*)pBmp->GetSurface()->pixels;
		unsigned char *pSrcPixels = (unsigned char*)hplMalloc(mvScreenSize.x * mvScreenSize.y * 4);

		SDL_LockSurface(pBmp->GetSurface());
		glReadBuffer(GL_BACK);
		glReadPixels(0,0,mvScreenSize.x,mvScreenSize.y,GL_RGBA,GL_UNSIGNED_BYTE,pSrcPixels);

		for(int y=0; y<mvScreenSize.y; ++y)
		{
			for(int x=0; x<mvScreenSize.x; ++x)
			{
				unsigned char* pDestPix = &pDestPixels[((mvScreenSize.x * y) + x) * 4];
				unsigned char* pSrcPix = &pSrcPixels[((mvScreenSize.x * ((mvScreenSize.y-1) - y))
														+ x) * 4];

				pDestPix[0] = pSrcPix[0];
				pDestPix[1] = pSrcPix[1];
				pDestPix[2] = pSrcPix[2];
				pDestPix[3] = 255;
			}
		}

		SDL_UnlockSurface(pBmp->GetSurface());
		SDL_SaveBMP(pBmp->GetSurface(),asFile.c_str());

		hplFree(pSrcPixels);
		hplDelete(pBmp);

	}

	//-----------------------------------------------------------------------

	iBitmap2D* cLowLevelGraphicsSDL::CreateBitmap2D(const cVector2l &avSize, unsigned int alBpp)
	{
		cSDLBitmap2D *pBmp = hplNew( cSDLBitmap2D, (mpPixelFormat) );
		pBmp->Create(avSize,alBpp);

		return pBmp;
	}

	//-----------------------------------------------------------------------

	iFontData* cLowLevelGraphicsSDL::CreateFontData(const tString &asName)
	{
		return hplNew( cSDLFontData, (asName, this) );
	}

	//-----------------------------------------------------------------------

	iBitmap2D* cLowLevelGraphicsSDL::CreateBitmap2DFromSurface(SDL_Surface* apSurface,const tString& asType)
	{
		cSDLBitmap2D *pBmp = hplNew( cSDLBitmap2D, (apSurface,mpPixelFormat,asType) );

		pBmp->msType = asType;

		return pBmp;
	}


	//-----------------------------------------------------------------------

	iGpuProgram* cLowLevelGraphicsSDL::CreateGpuProgram(const tString& asName, eGpuProgramType aType)
	{
		return hplNew( cGLSLProgram, (asName, aType) );
	}

	//-----------------------------------------------------------------------

	iPixelFormat* cLowLevelGraphicsSDL::GetPixelFormat()
	{
		return mpPixelFormat;
	}

	//-----------------------------------------------------------------------

	iTexture* cLowLevelGraphicsSDL::CreateTexture(bool abUseMipMaps, eTextureType aType, eTextureTarget aTarget)
	{
		return hplNew( cSDLTexture, ("",mpPixelFormat,this,aType, abUseMipMaps, aTarget) );
	}

	//-----------------------------------------------------------------------

	iTexture* cLowLevelGraphicsSDL::CreateTexture(const tString &asName,bool abUseMipMaps, eTextureType aType, eTextureTarget aTarget)
	{
		return hplNew( cSDLTexture, (asName,mpPixelFormat,this,aType, abUseMipMaps, aTarget) );
	}

	//-----------------------------------------------------------------------

	iTexture* cLowLevelGraphicsSDL::CreateTexture(iBitmap2D* apBmp,bool abUseMipMaps, eTextureType aType,
												eTextureTarget aTarget)
	{
		cSDLTexture *pTex = hplNew( cSDLTexture, ("",mpPixelFormat,this,aType, abUseMipMaps, aTarget) );
		pTex->CreateFromBitmap(apBmp);

		return pTex;
	}

	//-----------------------------------------------------------------------

	iTexture* cLowLevelGraphicsSDL::CreateTexture(const cVector2l& avSize,int alBpp,cColor aFillCol,
											bool abUseMipMaps, eTextureType aType, eTextureTarget aTarget)
	{
		cSDLTexture *pTex=NULL;

		if(aType==eTextureType_RenderTarget)
		{
			pTex = hplNew( cSDLTexture, ("",mpPixelFormat,this,aType, abUseMipMaps, aTarget) );
			pTex->Create(avSize.x, avSize.y, aFillCol);
		}
		else
		{
			iBitmap2D* pBmp = CreateBitmap2D(avSize,alBpp);
			pBmp->FillRect(cRect2l(0,0,0,0),aFillCol);

			pTex = hplNew( cSDLTexture, ("",mpPixelFormat,this,aType, abUseMipMaps, aTarget) );
			bool bRet = pTex->CreateFromBitmap(pBmp);

			hplDelete(pBmp);

			if(bRet==false){
				hplDelete(pTex);
				return NULL;
			}
		}
		return pTex;
	}


	//-----------------------------------------------------------------------


	void cLowLevelGraphicsSDL::PushMatrix(eMatrix aMtxType)
	{
		SetMatrixMode(aMtxType);
		glPushMatrix();
	}

	//-----------------------------------------------------------------------


	void cLowLevelGraphicsSDL::PopMatrix(eMatrix aMtxType)
	{
		SetMatrixMode(aMtxType);
		glPopMatrix();
	}
	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetMatrix(eMatrix aMtxType, const cMatrixf& a_mtxA)
	{
		SetMatrixMode(aMtxType);
		cMatrixf mtxTranpose = a_mtxA.GetTranspose();
		glLoadMatrixf(mtxTranpose.v);
	}

	//-----------------------------------------------------------------------


	void cLowLevelGraphicsSDL::SetIdentityMatrix(eMatrix aMtxType)
	{
		SetMatrixMode(aMtxType);
		glLoadIdentity();
	}

	//-----------------------------------------------------------------------


	void cLowLevelGraphicsSDL::TranslateMatrix(eMatrix aMtxType, const cVector3f &avPos)
	{
		SetMatrixMode(aMtxType);
		glTranslatef(avPos.x,avPos.y,avPos.z);
	}

	//-----------------------------------------------------------------------


	/**
	 * \todo fix so that there are X, Y , Z versions of this one.
	 * \param aMtxType
	 * \param &avRot
	 */
	void cLowLevelGraphicsSDL::RotateMatrix(eMatrix aMtxType, const cVector3f &avRot)
	{
		SetMatrixMode(aMtxType);
		glRotatef(1,avRot.x,avRot.y,avRot.z);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::ScaleMatrix(eMatrix aMtxType, const cVector3f &avScale)
	{
		SetMatrixMode(aMtxType);
		glScalef(avScale.x,avScale.y,avScale.z);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetOrthoProjection(const cVector2f& avSize, float afMin, float afMax)
	{
		glMatrixMode(GL_PROJECTION);
		glLoadIdentity();
		glOrtho(0,avSize.x,avSize.y,0,afMin,afMax);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetTexture(unsigned int alUnit,iTexture* apTex)
	{
		/* Match the original HPL1 SDL1/Cg state contract: a cached texture bind
		   returns without changing GL_ACTIVE_TEXTURE. Moving the active-unit
		   change before this cache check was a port-only change; because render
		   state visits every unit, it left the last unit selected even when its
		   binding was unchanged. SetTextureConstantColor and legacy texture-env
		   combiners intentionally operate on the caller's active unit. */
		if(apTex == mpCurrentTexture[alUnit]) return;
		if(GLEE_ARB_multitexture)
			glActiveTexture(GL_TEXTURE0_ARB + alUnit);

		GLenum NewTarget=0;
		if(apTex)
			NewTarget = GetGLTextureTargetEnum(apTex->GetTarget());
		GLenum LastTarget=0;
		if(mpCurrentTexture[alUnit])
			LastTarget = GetGLTextureTargetEnum(mpCurrentTexture[alUnit]->GetTarget());

		// Requested texture unit was selected before the cache check above.

		//If the current texture in this unit is a render target, unbind it.
		if(mpCurrentTexture[alUnit]){
			if(mpCurrentTexture[alUnit]->GetTextureType() == eTextureType_RenderTarget)
			{
				cSDLTexture *pSDLTex = static_cast<cSDLTexture *> (mpCurrentTexture[alUnit]);

				glBindTexture(LastTarget, pSDLTex->GetTextureHandle());
				cPBuffer* pBuffer = pSDLTex->GetPBuffer();
				pBuffer->UnBind();
			}
		}

		//Disable this unit if NULL
		if(apTex == NULL)
		{
			glDisable(LastTarget);
			//glBindTexture(LastTarget,0);
		}
		//Enable the unit, set the texture handle and bind the pbuffer
		else
		{
			if(NewTarget != LastTarget) glDisable(LastTarget);

			cSDLTexture *pSDLTex = static_cast<cSDLTexture*> (apTex);

			glBindTexture(NewTarget, pSDLTex->GetTextureHandle());
			glEnable(NewTarget);

			//if it is a render target we need to do some more binding.
			if(pSDLTex->GetTextureType() == eTextureType_RenderTarget)
			{
				cPBuffer* pBuffer = pSDLTex->GetPBuffer();
				pBuffer->Bind();
			}
		}

		mpCurrentTexture[alUnit] = apTex;
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetActiveTextureUnit(unsigned int alUnit)
	{
		glActiveTexture(GL_TEXTURE0_ARB + alUnit);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetTextureEnv(eTextureParam aParam, int alVal)
	{
		GLenum lParam = GetGLTextureParamEnum(aParam);

		glTexEnvi(GL_TEXTURE_ENV,GL_TEXTURE_ENV_MODE,GL_COMBINE_ARB);

		if(aParam==eTextureParam_ColorFunc || aParam==eTextureParam_AlphaFunc){
			glTexEnvi(GL_TEXTURE_ENV,lParam,GetGLTextureFuncEnum((eTextureFunc)alVal));
		}
		else if(aParam>=eTextureParam_ColorSource0 && aParam<=eTextureParam_AlphaSource2){
			glTexEnvi(GL_TEXTURE_ENV,lParam,GetGLTextureSourceEnum((eTextureSource)alVal));
		}
		else if(aParam>=eTextureParam_ColorOp0 && aParam<=eTextureParam_AlphaOp2){
			glTexEnvi(GL_TEXTURE_ENV,lParam,GetGLTextureOpEnum((eTextureOp)alVal));
		}
		else {
			glTexEnvi(GL_TEXTURE_ENV,lParam,alVal);
		}
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetTextureConstantColor(const cColor &aColor)
	{
		float vColor[4] = {	aColor.r, aColor.g, aColor.b, aColor.a	};

		glTexEnvfv(GL_TEXTURE_ENV, GL_TEXTURE_ENV_COLOR, &vColor[0]);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetColor(const cColor &aColor)
	{
		glColor4f(aColor.r, aColor.g, aColor.b, aColor.a);
	}

	//-----------------------------------------------------------------------

	iVertexBuffer* cLowLevelGraphicsSDL::CreateVertexBuffer(tVertexFlag aFlags,
														eVertexBufferDrawType aDrawType,
														eVertexBufferUsageType aUsageType,
														int alReserveVtxSize,int alReserveIdxSize)
	{
		//return hplNew( cVertexBufferVBO,(this, aFlags,aDrawType,aUsageType,alReserveVtxSize,alReserveIdxSize) );
		//return hplNew( cVertexBufferOGL, (this, aFlags,aDrawType,aUsageType,alReserveVtxSize,alReserveIdxSize) );

		if(GetCaps(eGraphicCaps_VertexBufferObject))
		{
			return hplNew( cVertexBufferVBO, (this, aFlags,aDrawType,aUsageType,alReserveVtxSize,alReserveIdxSize) );
		}
		else
		{
			//Error("VBO is not supported, using Vertex array!\n");
			return hplNew( cVertexBufferOGL, (this, aFlags,aDrawType,aUsageType,alReserveVtxSize,alReserveIdxSize) );
		}
	}


	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::DrawRect(const cVector2f &avPos,const cVector2f &avSize,float afZ)
	{
		glColor4f(1,1,1,1);
		glBegin(GL_QUADS);
		{
			glTexCoord2f(0.0, 0.0); glVertex3f(avPos.x, avPos.y,afZ);
			glTexCoord2f(1.0, 0.0); glVertex3f(avPos.x+avSize.x, avPos.y,afZ);
			glTexCoord2f(1.0, 1.0); glVertex3f(avPos.x+avSize.x, avPos.y+avSize.y,afZ);
			glTexCoord2f(0.0, 1.0); glVertex3f(avPos.x, avPos.y+avSize.y,afZ);
		}
		glEnd();
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::FlushRendering()
	{
		glFlush();
	}
	void cLowLevelGraphicsSDL::SwapBuffers()
	{
		// SDL 1.2 changed the display's gamma ramp after all scene and GUI drawing.
		// Reproduce that only on the default framebuffer, never on intermediate
		// render targets, and keep neutral gamma (1.0) bit-for-bit untouched.
		if (mpRenderTarget == NULL && mvScreenSize.x > 0 && mvScreenSize.y > 0)
			ApplyDisplayGamma(mfGammaCorrection, (int)mvScreenSize.x, (int)mvScreenSize.y);
		glFlush();
		SDL_GL_SwapWindow(mpWindow);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::DrawTri(const tVertexVec &avVtx)
	{
		assert(avVtx.size()==3);

		glBegin(GL_TRIANGLES);
		{
			for(int i=0;i<3;i++){
				glTexCoord3f(avVtx[i].tex.x,avVtx[i].tex.y,avVtx[i].tex.z);
				glColor4f(avVtx[i].col.r,avVtx[i].col.g,avVtx[i].col.b,avVtx[i].col.a);
				glVertex3f(avVtx[i].pos.x,avVtx[i].pos.y,avVtx[i].pos.z);
			}
		}
		glEnd();
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::DrawTri(const cVertex* avVtx)
	{
		glBegin(GL_TRIANGLES);
		{
			for(int i=0;i<3;i++){
				glTexCoord3f(avVtx[i].tex.x,avVtx[i].tex.y,avVtx[i].tex.z);
				glColor4f(avVtx[i].col.r,avVtx[i].col.g,avVtx[i].col.b,avVtx[i].col.a);
				glVertex3f(avVtx[i].pos.x,avVtx[i].pos.y,avVtx[i].pos.z);
			}
		}
		glEnd();
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::DrawQuad(const tVertexVec &avVtx)
	{
		assert(avVtx.size()==4);

		glBegin(GL_QUADS);
		{
			for(int i=0;i<4;i++){
				glTexCoord3f(avVtx[i].tex.x,avVtx[i].tex.y,avVtx[i].tex.z);
				glColor4f(avVtx[i].col.r,avVtx[i].col.g,avVtx[i].col.b,avVtx[i].col.a);
				glVertex3f(avVtx[i].pos.x,avVtx[i].pos.y,avVtx[i].pos.z);
			}
		}
		glEnd();
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::DrawQuadMultiTex(const tVertexVec &avVtx,const tVector3fVec &avExtraUvs)
	{
		int lExtraUnits = (int)avExtraUvs.size()/4;
		glBegin(GL_QUADS);
		{
			for(int i=0;i<4;i++)
			{
				glMultiTexCoord3f(GL_TEXTURE0_ARB,avVtx[i].tex.x,avVtx[i].tex.y,avVtx[i].tex.z);

				for(int unit=0; unit<lExtraUnits; ++unit)
				{
					glMultiTexCoord3f(GL_TEXTURE0_ARB + unit + 1,
										avExtraUvs[unit*4 + i].x, avExtraUvs[unit*4 + i].y, avExtraUvs[unit*4 + i].z);
				}

				glColor4f(avVtx[i].col.r,avVtx[i].col.g,avVtx[i].col.b,avVtx[i].col.a);
				glVertex3f(avVtx[i].pos.x,avVtx[i].pos.y,avVtx[i].pos.z);
			}
		}
		glEnd();

	}


	//-----------------------------------------------------------------------

	iOcclusionQuery* cLowLevelGraphicsSDL::CreateOcclusionQuery()
	{
		return hplNew(cOcclusionQueryOGL, () );
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::DestroyOcclusionQuery(iOcclusionQuery *apQuery)
	{
		if(apQuery)	hplDelete(apQuery);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::ClearScreen()
	{
		GLbitfield bitmask=0;

		if(mbClearColor)bitmask |= GL_COLOR_BUFFER_BIT;
		if(mbClearDepth)bitmask |= GL_DEPTH_BUFFER_BIT;
		if(mbClearStencil)bitmask |= GL_STENCIL_BUFFER_BIT;

		glClear(bitmask);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetClearColor(const cColor& aCol){
		glClearColor(aCol.r, aCol.g, aCol.b, aCol.a);
	}
	void cLowLevelGraphicsSDL::SetClearDepth(float afDepth){
		glClearDepth(afDepth);
	}
	void cLowLevelGraphicsSDL::SetClearStencil(int alVal){
		glClearStencil(alVal);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetClearColorActive(bool abX){
		mbClearColor=abX;
	}
	void cLowLevelGraphicsSDL::SetClearDepthActive(bool abX){
		mbClearDepth=abX;
	}
	void cLowLevelGraphicsSDL::SetClearStencilActive(bool abX){
		mbClearStencil=abX;
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetColorWriteActive(bool abR,bool abG,bool abB,bool abA)
	{
		glColorMask(abR,abG,abB,abA);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetDepthWriteActive(bool abX)
	{
		glDepthMask(abX);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetDepthTestActive(bool abX)
	{
		if(abX) glEnable(GL_DEPTH_TEST);
		else glDisable(GL_DEPTH_TEST);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetDepthTestFunc(eDepthTestFunc aFunc)
	{
		glDepthFunc(GetGLDepthTestFuncEnum(aFunc));
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetAlphaTestActive(bool abX)
	{
		if(abX) glEnable(GL_ALPHA_TEST);
		else glDisable(GL_ALPHA_TEST);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetAlphaTestFunc(eAlphaTestFunc aFunc,float afRef)
	{
		glAlphaFunc(GetGLAlphaTestFuncEnum(aFunc),afRef);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetStencilActive(bool abX)
	{
		if(abX) glEnable(GL_STENCIL_TEST);
		else glDisable(GL_STENCIL_TEST);
	}

	//-----------------------------------------------------------------------

	/*void cLowLevelGraphicsSDL::SetStencilTwoSideActive(bool abX)
	{
		if(GLEE_EXT_stencil_two_side)
		{
			glEnable(GL_STENCIL_TEST_TWO_SIDE_EXT);
		}
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetStencilFace(eStencilFace aFace)
	{
		if(GLEE_EXT_stencil_two_side)
		{
			if(aFace == eStencilFace_Front) glActiveStencilFaceEXT(GL_FRONT);
			else							glActiveStencilFaceEXT(GL_BACK);
		}
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetStencilFunc(eStencilFunc aFunc,int alRef, unsigned int aMask)
	{
		glStencilFunc(GetGLStencilFuncEnum(aFunc), alRef, aMask);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetStencilOp(eStencilOp aFailOp,eStencilOp aZFailOp,eStencilOp aZPassOp)
	{
		glStencilOp(GetGLStencilOpEnum(aFailOp), GetGLStencilOpEnum(aZFailOp),
					GetGLStencilOpEnum(aZPassOp));
	}*/

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetStencil(eStencilFunc aFunc,int alRef, unsigned int aMask,
					eStencilOp aFailOp,eStencilOp aZFailOp,eStencilOp aZPassOp)
	{
		if(GLEE_EXT_stencil_two_side)
		{
			//glDisable(GL_STENCIL_TEST_TWO_SIDE_EXT);//shouldn't be needed..
			glActiveStencilFaceEXT(GL_FRONT);
		}
		glStencilFunc(GetGLStencilFuncEnum(aFunc), alRef, aMask);

		glStencilOp(GetGLStencilOpEnum(aFailOp), GetGLStencilOpEnum(aZFailOp),
					GetGLStencilOpEnum(aZPassOp));
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetStencilTwoSide(eStencilFunc aFrontFunc,eStencilFunc aBackFunc,
					int alRef, unsigned int aMask,
					eStencilOp aFrontFailOp,eStencilOp aFrontZFailOp,eStencilOp aFrontZPassOp,
					eStencilOp aBackFailOp,eStencilOp aBackZFailOp,eStencilOp aBackZPassOp)
	{
		//Nvidia implementation
		if(GLEE_EXT_stencil_two_side)
		{
			glEnable(GL_STENCIL_TEST_TWO_SIDE_EXT);

			//Front
			glActiveStencilFaceEXT(GL_FRONT);
			glStencilFunc(GetGLStencilFuncEnum(aFrontFunc), alRef, aMask);

			glStencilOp(GetGLStencilOpEnum(aFrontFailOp), GetGLStencilOpEnum(aFrontZFailOp),
						GetGLStencilOpEnum(aFrontZPassOp));
			//Back
			glActiveStencilFaceEXT(GL_BACK);
			glStencilFunc(GetGLStencilFuncEnum(aBackFunc), alRef, aMask);

			glStencilOp(GetGLStencilOpEnum(aBackFailOp), GetGLStencilOpEnum(aBackZFailOp),
						GetGLStencilOpEnum(aBackZPassOp));
		}
		//Ati implementation
		else if(GLEE_ATI_separate_stencil)
		{
			//Front
			glStencilOpSeparateATI( GL_FRONT, GetGLStencilOpEnum(aFrontFailOp),
								GetGLStencilOpEnum(aFrontZFailOp),
								GetGLStencilOpEnum(aFrontZPassOp));
			//Back
			glStencilOpSeparateATI( GL_BACK, GetGLStencilOpEnum(aBackFailOp),
								GetGLStencilOpEnum(aBackZFailOp),
								GetGLStencilOpEnum(aBackZPassOp));

			//Front and Back function
			glStencilFuncSeparateATI(GetGLStencilFuncEnum(aFrontFunc),
									GetGLStencilFuncEnum(aBackFunc),
									alRef, aMask);
		}
		else
		{
			FatalError("Only single sided stencil supported!\n");
		}
	}

	void cLowLevelGraphicsSDL::SetStencilTwoSide(bool abX)
	{
		if(GLEE_EXT_stencil_two_side)
		{
			glDisable(GL_STENCIL_TEST_TWO_SIDE_EXT);
		}
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetCullActive(bool abX)
	{
		if(abX) glEnable(GL_CULL_FACE);
		else glDisable(GL_CULL_FACE);
		glCullFace(GL_BACK);
	}
	void cLowLevelGraphicsSDL::SetCullMode(eCullMode aMode)
	{
		glCullFace(GL_BACK);
		if(aMode == eCullMode_Clockwise) glFrontFace(GL_CCW);
		else							glFrontFace(GL_CW);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetScissorActive(bool abX)
	{
		if(abX) glEnable(GL_SCISSOR_TEST);
		else glDisable(GL_SCISSOR_TEST);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetScissorRect(const cRect2l &aRect)
	{
		glScissor(aRect.x, (mvScreenSize.y - aRect.y - 1)-aRect.h, aRect.w, aRect.h);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetBlendActive(bool abX)
	{
		if(abX)
			glEnable(GL_BLEND);
		else
			glDisable(GL_BLEND);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetBlendFunc(eBlendFunc aSrcFactor, eBlendFunc aDestFactor)
	{
		glBlendFunc(GetGLBlendEnum(aSrcFactor),GetGLBlendEnum(aDestFactor));
	}

	//-----------------------------------------------------------------------


	void cLowLevelGraphicsSDL::SetBlendFuncSeparate(eBlendFunc aSrcFactorColor, eBlendFunc aDestFactorColor,
		eBlendFunc aSrcFactorAlpha, eBlendFunc aDestFactorAlpha)
	{
		if(GLEE_EXT_blend_func_separate)
		{
			glBlendFuncSeparateEXT(GetGLBlendEnum(aSrcFactorColor),
								GetGLBlendEnum(aDestFactorColor),
								GetGLBlendEnum(aSrcFactorAlpha),
								GetGLBlendEnum(aDestFactorAlpha));
		}
		else
		{
			glBlendFunc(GetGLBlendEnum(aSrcFactorColor),GetGLBlendEnum(aDestFactorColor));
		}
	}


	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::DrawQuad(const tVertexVec &avVtx, const cColor aCol)
	{
		assert(avVtx.size()==4);

		glBegin(GL_QUADS);
		{
			//Make all this inline??
			for(int i=0;i<4;i++){
				glTexCoord3f(avVtx[i].tex.x,avVtx[i].tex.y,avVtx[i].tex.z);
				glColor4f(aCol.r,aCol.g,aCol.b,aCol.a);
				glVertex3f(avVtx[i].pos.x,avVtx[i].pos.y,avVtx[i].pos.z);
			}
		}
		glEnd();
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::DrawQuad(const tVertexVec &avVtx,const float afZ)
	{
		assert(avVtx.size()==4);

		glBegin(GL_QUADS);
		{
			//Make all this inline??
			for(int i=0;i<4;i++){
				glTexCoord3f(avVtx[i].tex.x,avVtx[i].tex.y,afZ);
				glColor4f(avVtx[i].col.r,avVtx[i].col.g,avVtx[i].col.b,avVtx[i].col.a);
				glVertex3f(avVtx[i].pos.x,avVtx[i].pos.y,avVtx[i].pos.z);
			}
		}
		glEnd();
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::DrawQuad(const tVertexVec &avVtx,const float afZ,const cColor &aCol)
	{
		assert(avVtx.size()==4);

		glBegin(GL_QUADS);
		{
			//Make all this inline??
			for(int i=0;i<4;i++){
				glTexCoord3f(avVtx[i].tex.x,avVtx[i].tex.y,afZ);
				glColor4f(aCol.r,aCol.g,aCol.b,aCol.a);
				glVertex3f(avVtx[i].pos.x,avVtx[i].pos.y,avVtx[i].pos.z);
			}
		}
		glEnd();
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::AddVertexToBatch(const cVertex *apVtx)
	{
		//Coord
		mpVertexArray[mlVertexCount + 0] =	apVtx->pos.x;
		mpVertexArray[mlVertexCount + 1] =	apVtx->pos.y;
		mpVertexArray[mlVertexCount + 2] =	apVtx->pos.z;
		//Color
		mpVertexArray[mlVertexCount + 3] =	apVtx->col.r;
		mpVertexArray[mlVertexCount + 4] =	apVtx->col.g;
		mpVertexArray[mlVertexCount + 5] =	apVtx->col.b;
		mpVertexArray[mlVertexCount + 6] =	apVtx->col.a;
		//Texture coord
		mpVertexArray[mlVertexCount + 7] =	apVtx->tex.x;
		mpVertexArray[mlVertexCount + 8] =	apVtx->tex.y;
		mpVertexArray[mlVertexCount + 9] =	apVtx->tex.z;
		//Normal coord
		mpVertexArray[mlVertexCount + 10] =	apVtx->norm.x;
		mpVertexArray[mlVertexCount + 11] =	apVtx->norm.y;
		mpVertexArray[mlVertexCount + 12] =	apVtx->norm.z;

		mlVertexCount = mlVertexCount + mlBatchStride;

		if(mlVertexCount/mlBatchStride >= mlBatchArraySize)
		{
			//Make the array larger.
		}
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::AddVertexToBatch(const cVertex *apVtx, const cVector3f* avTransform)
	{
		//Coord
		mpVertexArray[mlVertexCount + 0] =	apVtx->pos.x+avTransform->x;
		mpVertexArray[mlVertexCount + 1] =	apVtx->pos.y+avTransform->y;
		mpVertexArray[mlVertexCount + 2] =	apVtx->pos.z+avTransform->z;

		/*Log("Trans: %s\n",avTransform->ToString().c_str());
		Log("Adding: %f:%f:%f\n",mpVertexArray[mlVertexCount + 0],
									mpVertexArray[mlVertexCount + 1],
									mpVertexArray[mlVertexCount + 2]);*/
		//Color
		mpVertexArray[mlVertexCount + 3] =	apVtx->col.r;
		mpVertexArray[mlVertexCount + 4] =	apVtx->col.g;
		mpVertexArray[mlVertexCount + 5] =	apVtx->col.b;
		mpVertexArray[mlVertexCount + 6] =	apVtx->col.a;
		//Texture coord
		mpVertexArray[mlVertexCount + 7] =	apVtx->tex.x;
		mpVertexArray[mlVertexCount + 8] =	apVtx->tex.y;
		mpVertexArray[mlVertexCount + 9] =	apVtx->tex.z;

		/*Log("Tex: %f:%f:%f\n",mpVertexArray[mlVertexCount + 7],
			mpVertexArray[mlVertexCount + 8],
			mpVertexArray[mlVertexCount + 9]);*/

		//Normal coord
		mpVertexArray[mlVertexCount + 10] =	apVtx->norm.x;
		mpVertexArray[mlVertexCount + 11] =	apVtx->norm.y;
		mpVertexArray[mlVertexCount + 12] =	apVtx->norm.z;

		mlVertexCount = mlVertexCount + mlBatchStride;

		if(mlVertexCount/mlBatchStride >= mlBatchArraySize)
		{
			//Make the array larger.
		}
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::AddVertexToBatch(const cVertex *apVtx, const cMatrixf* aMtx)
	{

	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::AddVertexToBatch_Size2D(const cVertex *apVtx, const cVector3f* avTransform,
		const cColor* apCol,const float& mfW, const float& mfH)
	{
		//Coord
		mpVertexArray[mlVertexCount + 0] =	avTransform->x + mfW;
		mpVertexArray[mlVertexCount + 1] =	avTransform->y + mfH;
		mpVertexArray[mlVertexCount + 2] =	avTransform->z;

		//Color
		mpVertexArray[mlVertexCount + 3] =	apCol->r;
		mpVertexArray[mlVertexCount + 4] =	apCol->g;
		mpVertexArray[mlVertexCount + 5] =	apCol->b;
		mpVertexArray[mlVertexCount + 6] =	apCol->a;

		//Texture coord
		mpVertexArray[mlVertexCount + 7] =	apVtx->tex.x;
		mpVertexArray[mlVertexCount + 8] =	apVtx->tex.y;
		mpVertexArray[mlVertexCount + 9] =	apVtx->tex.z;


		mlVertexCount = mlVertexCount + mlBatchStride;

		if(mlVertexCount/mlBatchStride >= mlBatchArraySize)
		{
			//Make the array larger.
		}
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::AddVertexToBatch_Raw(	const cVector3f& avPos, const cColor &aColor,
														const cVector3f& avTex)
	{
		//Coord
		mpVertexArray[mlVertexCount + 0] =	avPos.x;
		mpVertexArray[mlVertexCount + 1] =	avPos.y;
		mpVertexArray[mlVertexCount + 2] =	avPos.z;

		//Color
		mpVertexArray[mlVertexCount + 3] =	aColor.r;
		mpVertexArray[mlVertexCount + 4] =	aColor.g;
		mpVertexArray[mlVertexCount + 5] =	aColor.b;
		mpVertexArray[mlVertexCount + 6] =	aColor.a;

		//Texture coord
		mpVertexArray[mlVertexCount + 7] =	avTex.x;
		mpVertexArray[mlVertexCount + 8] =	avTex.y;
		mpVertexArray[mlVertexCount + 9] =	avTex.z;


		mlVertexCount = mlVertexCount + mlBatchStride;
	}


	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::AddIndexToBatch(int alIndex)
	{
		mpIndexArray[mlIndexCount] = alIndex;
		mlIndexCount++;

		if(mlIndexCount>=mlBatchArraySize)
		{
			//Make the array larger.
		}
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::AddTexCoordToBatch(unsigned int alUnit,const cVector3f *apCoord)
	{
		unsigned int lCount = mlTexCoordArrayCount[alUnit];

		mpTexCoordArray[alUnit][lCount+0] = apCoord->x;
		mpTexCoordArray[alUnit][lCount+1] = apCoord->y;
		mpTexCoordArray[alUnit][lCount+2] = apCoord->z;

		mlTexCoordArrayCount[alUnit]+=3;
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetBatchTextureUnitActive(unsigned int alUnit,bool abActive)
	{
		glClientActiveTexture(GL_TEXTURE0_ARB+alUnit);

		if(abActive==false){
			glTexCoordPointer(3,GL_FLOAT,sizeof(float)*mlBatchStride, &mpVertexArray[7]);
		}
		else {
			glTexCoordPointer(3,GL_FLOAT,0, &mpTexCoordArray[alUnit][0]);
		}
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::FlushTriBatch(tVtxBatchFlag aTypeFlags, bool abAutoClear)
	{
		SetVtxBatchStates(aTypeFlags);
		SetUpBatchArrays();

		glDrawElements(GL_TRIANGLES,mlIndexCount,GL_UNSIGNED_INT, mpIndexArray);

		if(abAutoClear){
			mlIndexCount = 0;
			mlVertexCount = 0;
			for(int i=0;i<MAX_TEXTUREUNITS;i++)
				mlTexCoordArrayCount[i]=0;
		}
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::FlushQuadBatch(tVtxBatchFlag aTypeFlags, bool abAutoClear)
	{
		SetVtxBatchStates(aTypeFlags);
		SetUpBatchArrays();

		glDrawElements(GL_QUADS,mlIndexCount,GL_UNSIGNED_INT, mpIndexArray);

		if(abAutoClear){
			mlIndexCount = 0;
			mlVertexCount = 0;
			for(int i=0;i<MAX_TEXTUREUNITS;i++)
				mlTexCoordArrayCount[i]=0;
		}
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::ClearBatch()
	{
		mlIndexCount = 0;
		mlVertexCount = 0;
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::DrawLine(const cVector3f& avBegin, const cVector3f& avEnd, cColor aCol)
	{
		SetTexture(0,NULL);
		//SetBlendActive(false);
		glColor4f(aCol.r,aCol.g,aCol.b,aCol.a);
		glBegin(GL_LINES);
		{
			glVertex3f(avBegin.x,avBegin.y,avBegin.z);
			glVertex3f(avEnd.x,avEnd.y,avEnd.z);
		}
		glEnd();
	}

	void cLowLevelGraphicsSDL::DrawBoxMaxMin(const cVector3f& avMax, const cVector3f& avMin, cColor aCol)
	{
		SetTexture(0,NULL);
		SetBlendActive(false);
		glColor4f(aCol.r,aCol.g,aCol.b,aCol.a);

		glBegin(GL_LINES);
		{
			//Pos Z Quad
			glVertex3f(avMax.x,avMax.y,avMax.z);
			glVertex3f(avMin.x,avMax.y,avMax.z);

			glVertex3f(avMax.x,avMax.y,avMax.z);
			glVertex3f(avMax.x,avMin.y,avMax.z);

			glVertex3f(avMin.x,avMax.y,avMax.z);
			glVertex3f(avMin.x,avMin.y,avMax.z);

			glVertex3f(avMin.x,avMin.y,avMax.z);
			glVertex3f(avMax.x,avMin.y,avMax.z);

			//Neg Z Quad
			glVertex3f(avMax.x,avMax.y,avMin.z);
			glVertex3f(avMin.x,avMax.y,avMin.z);

			glVertex3f(avMax.x,avMax.y,avMin.z);
			glVertex3f(avMax.x,avMin.y,avMin.z);

			glVertex3f(avMin.x,avMax.y,avMin.z);
			glVertex3f(avMin.x,avMin.y,avMin.z);

			glVertex3f(avMin.x,avMin.y,avMin.z);
			glVertex3f(avMax.x,avMin.y,avMin.z);

			//Lines between
			glVertex3f(avMax.x,avMax.y,avMax.z);
			glVertex3f(avMax.x,avMax.y,avMin.z);

			glVertex3f(avMin.x,avMax.y,avMax.z);
			glVertex3f(avMin.x,avMax.y,avMin.z);

			glVertex3f(avMin.x,avMin.y,avMax.z);
			glVertex3f(avMin.x,avMin.y,avMin.z);

			glVertex3f(avMax.x,avMin.y,avMax.z);
			glVertex3f(avMax.x,avMin.y,avMin.z);
		}
		glEnd();

	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::DrawSphere(const cVector3f& avPos, float afRadius, cColor aCol)
	{
		int alSegments = 32;
		float afAngleStep = k2Pif /(float)alSegments;

		SetTexture(0,NULL);
		SetBlendActive(false);
		glColor4f(aCol.r,aCol.g,aCol.b,aCol.a);
		glBegin(GL_LINES);
		{
			//X Circle:
			for(float a=0; a< k2Pif; a+= afAngleStep)
			{
				glVertex3f(avPos.x, avPos.y + sin(a)*afRadius,
									avPos.z + cos(a)*afRadius);

				glVertex3f(avPos.x, avPos.y + sin(a+afAngleStep)*afRadius,
									avPos.z + cos(a+afAngleStep)*afRadius);
			}

			//Y Circle:
			for(float a=0; a< k2Pif; a+= afAngleStep)
			{
				glVertex3f(avPos.x + cos(a)*afRadius, avPos.y,
									avPos.z + sin(a)*afRadius);

				glVertex3f(avPos.x + cos(a+afAngleStep)*afRadius, avPos.y ,
							avPos.z+ sin(a+afAngleStep)*afRadius);
			}

			//Z Circle:
			for(float a=0; a< k2Pif; a+= afAngleStep)
			{
				glVertex3f(avPos.x + cos(a)*afRadius, avPos.y + sin(a)*afRadius, avPos.z);

				glVertex3f(avPos.x + cos(a+afAngleStep)*afRadius,
							avPos.y + sin(a+afAngleStep)*afRadius,
							avPos.z);
			}

		}
		glEnd();
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::DrawLine2D(const cVector2f& avBegin, const cVector2f& avEnd, float afZ, cColor aCol)
	{
		SetTexture(0,NULL);
		SetBlendActive(false);
		glColor4f(aCol.r,aCol.g,aCol.b,aCol.a);
		glBegin(GL_LINES);
		{
			glVertex3f(avBegin.x,avBegin.y,afZ);
			glVertex3f(avEnd.x,avEnd.y,afZ);
		}
		glEnd();
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::DrawLineRect2D(const cRect2f& aRect, float afZ, cColor aCol)
	{
		SetTexture(0, NULL);
		SetBlendActive(false);
		glColor4f(aCol.r,aCol.g,aCol.b,aCol.a);
		glBegin(GL_LINE_STRIP);
		{
			glVertex3f(aRect.x,aRect.y,afZ);
			glVertex3f(aRect.x+aRect.w,aRect.y,afZ);
			glVertex3f(aRect.x+aRect.w,aRect.y+aRect.h,afZ);
			glVertex3f(aRect.x,aRect.y+aRect.h,afZ);
			glVertex3f(aRect.x,aRect.y,afZ);
		}
		glEnd();
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::DrawFilledRect2D(const cRect2f& aRect, float afZ, cColor aCol)
	{
		SetTexture(0, NULL);
		glColor4f(aCol.r,aCol.g,aCol.b,aCol.a);
		glBegin(GL_QUADS);
		{
			glVertex3f(aRect.x,aRect.y,afZ);
			glVertex3f(aRect.x+aRect.w,aRect.y,afZ);
			glVertex3f(aRect.x+aRect.w,aRect.y+aRect.h,afZ);
			glVertex3f(aRect.x,aRect.y+aRect.h,afZ);
		}
		glEnd();
	}

	//-----------------------------------------------------------------------

	/**
	 * \todo Implement this.
	 * \param avCenter
	 * \param afRadius
	 * \param afZ
	 * \param aCol
	 */
	void cLowLevelGraphicsSDL::DrawLineCircle2D(const cVector2f& avCenter, float afRadius, float afZ, cColor aCol)
	{
		//Implement later
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::CopyContextToTexure(iTexture* apTex, const cVector2l &avPos,
							const cVector2l &avSize, const cVector2l &avTexOffset)
	{
		if(apTex==NULL)return;

		int lScreenY = (mvScreenSize.y - avSize.y) - avPos.y;
		int lTexY = (apTex->GetHeight() - avSize.y) - avTexOffset.y;

		//Log("TExoffset: %d %d\n",avTexOffset.x,lTexY);
		//Log("ScreenOffset: %d %d (h: %d s: %d p: %d)\n",avPos.x,lScreenY,mvScreenSize.y,
		//												avSize.y,avPos.y);

		SetTexture(0, apTex);
#if defined(__ANDROID__) || defined(HPL_USE_GLES)
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GetGLTextureTargetEnum(apTex->GetTarget()),
			static_cast<cSDLTexture*>(apTex)->GetTextureHandle());
#endif
		glCopyTexSubImage2D(GetGLTextureTargetEnum(apTex->GetTarget()),0,
							avTexOffset.x, lTexY,
							avPos.x, lScreenY, avSize.x, avSize.y);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetRenderTarget(iTexture* pTex)
	{
		if(pTex == mpRenderTarget)return;
		mpRenderTarget = pTex;

		if(pTex==NULL)
		{
			if (mpWindow && mSDLGLContext && !SDL_GL_MakeCurrent(mpWindow, mSDLGLContext))
				Log("Unable to restore the SDL3 OpenGL context: %s\n", SDL_GetError());
		}
		else
		{
			if(pTex->GetTextureType() != eTextureType_RenderTarget)return;

			cSDLTexture* pSDLTex = static_cast<cSDLTexture*>(pTex);
			cPBuffer* pPBuffer = pSDLTex->GetPBuffer();

			//pPBuffer->UnBind();//needed?

			if (!pPBuffer->MakeCurrentContext()){
				Log("PBuffer::Activate() failed.\n");
			}
		}


		// Keep the viewport in sync with whichever drawable/context is active.
		if (mpRenderTarget == NULL)
			glViewport(0, 0, (GLsizei)mvScreenSize.x, (GLsizei)mvScreenSize.y);
		else
			glViewport(0, 0, mpRenderTarget->GetWidth(), mpRenderTarget->GetHeight());
	}

	//-----------------------------------------------------------------------

	bool cLowLevelGraphicsSDL::RenderTargetHasZBuffer()
	{
		return true;
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::FlushRenderTarget()
	{


		//Old OGL 1.1 Code:
		/*if(mpRenderTarget!=NULL)
		{
			SetTexture(0, mpRenderTarget);

			//Log("w: %d\n",mpRenderTarget->GetWidth());

			glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 0, 0,
							mpRenderTarget->GetWidth(), mpRenderTarget->GetHeight(), 0);
		}*/
	}

	//-----------------------------------------------------------------------


	cVector2f cLowLevelGraphicsSDL::GetScreenSize()
	{
		return cVector2f((float)mvScreenSize.x, (float)mvScreenSize.y);
	}

	//-----------------------------------------------------------------------

	cVector2f cLowLevelGraphicsSDL::GetWindowSize()
	{
		if (mpWindow)
		{
			int width = 0, height = 0;
			if (SDL_GetWindowSize(mpWindow, &width, &height) && width > 0 && height > 0)
				return cVector2f((float)width, (float)height);
		}
		return GetScreenSize();
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::RefreshScreenSize()
	{
		if (!mpWindow) return;

		int width = 0, height = 0;
		if (!SDL_GetWindowSizeInPixels(mpWindow, &width, &height) || width <= 0 || height <= 0) return;
		if (mvScreenSize.x == width && mvScreenSize.y == height) return;

		mvScreenSize = cVector2l(width, height);
		Log("SDL3 drawable resized to %dx%d\n", width, height);
		if (mpRenderTarget == NULL && mSDLGLContext)
		{
			if (SDL_GL_MakeCurrent(mpWindow, mSDLGLContext))
				glViewport(0, 0, width, height);
			else
				Log("Could not make SDL3 OpenGL context current after resize: %s\n", SDL_GetError());
		}
	}

	//-----------------------------------------------------------------------

	cVector2f cLowLevelGraphicsSDL::GetVirtualSize()
	{
		return mvVirtualSize;
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetVirtualSize(cVector2f avSize)
	{
		mvVirtualSize = avSize;
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PRIVATE METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetUpBatchArrays()
	{
		//Set the arrays
		glVertexPointer(3,GL_FLOAT, sizeof(float)*mlBatchStride, mpVertexArray);
		glColorPointer(4,GL_FLOAT,sizeof(float)*mlBatchStride, &mpVertexArray[3]);
		glNormalPointer(GL_FLOAT,sizeof(float)*mlBatchStride, &mpVertexArray[10]);

		glClientActiveTexture(GL_TEXTURE0_ARB);
		glTexCoordPointer(3,GL_FLOAT,sizeof(float)*mlBatchStride, &mpVertexArray[7]);
		glClientActiveTexture(GL_TEXTURE1_ARB);
		glTexCoordPointer(3,GL_FLOAT,sizeof(float)*mlBatchStride, &mpVertexArray[7]);
		glClientActiveTexture(GL_TEXTURE2_ARB);
		glTexCoordPointer(3,GL_FLOAT,sizeof(float)*mlBatchStride, &mpVertexArray[7]);
	}

	//-----------------------------------------------------------------------

	void cLowLevelGraphicsSDL::SetVtxBatchStates(tVtxBatchFlag aFlags)
	{
		if(aFlags & eVtxBatchFlag_Position)	glEnableClientState(GL_VERTEX_ARRAY );
		else glDisableClientState(GL_VERTEX_ARRAY );

		if(aFlags & eVtxBatchFlag_Color0) glEnableClientState(GL_COLOR_ARRAY );
		else glDisableClientState(GL_COLOR_ARRAY );

		if(aFlags & eVtxBatchFlag_Normal) glEnableClientState(GL_NORMAL_ARRAY );
		else glDisableClientState(GL_NORMAL_ARRAY );


		if(aFlags & eVtxBatchFlag_Texture0){
			glClientActiveTexture(GL_TEXTURE0_ARB);
			glEnableClientState(GL_TEXTURE_COORD_ARRAY );
		}
		else {
			glClientActiveTexture(GL_TEXTURE0_ARB);
			glDisableClientState(GL_TEXTURE_COORD_ARRAY );
		}

		if(aFlags & eVtxBatchFlag_Texture1){
			glClientActiveTexture(GL_TEXTURE1_ARB);
			glEnableClientState(GL_TEXTURE_COORD_ARRAY );
		}
		else {
			glClientActiveTexture(GL_TEXTURE1_ARB);
			glDisableClientState(GL_TEXTURE_COORD_ARRAY );
		}

		if(aFlags & eVtxBatchFlag_Texture2){
			glClientActiveTexture(GL_TEXTURE2_ARB);
			glEnableClientState(GL_TEXTURE_COORD_ARRAY );
		}
		else {
			glClientActiveTexture(GL_TEXTURE2_ARB);
			glDisableClientState(GL_TEXTURE_COORD_ARRAY );
		}


	}

	//-----------------------------------------------------------------------

	GLenum cLowLevelGraphicsSDL::GetGLBlendEnum(eBlendFunc aType)
	{
		switch(aType)
		{
		case eBlendFunc_Zero:					return GL_ZERO;
		case eBlendFunc_One:					return GL_ONE;
		case eBlendFunc_SrcColor:				return GL_SRC_COLOR;
		case eBlendFunc_OneMinusSrcColor:		return GL_ONE_MINUS_SRC_COLOR;
		case eBlendFunc_DestColor:				return GL_DST_COLOR;
		case eBlendFunc_OneMinusDestColor:		return GL_ONE_MINUS_DST_COLOR;
		case eBlendFunc_SrcAlpha:				return GL_SRC_ALPHA;
		case eBlendFunc_OneMinusSrcAlpha:		return GL_ONE_MINUS_SRC_ALPHA;
		case eBlendFunc_DestAlpha:				return GL_DST_ALPHA;
		case eBlendFunc_OneMinusDestAlpha:		return GL_ONE_MINUS_DST_ALPHA;
		case eBlendFunc_SrcAlphaSaturate:		return GL_SRC_ALPHA_SATURATE;
		}
		return 0;
	}

	//-----------------------------------------------------------------------

	GLenum cLowLevelGraphicsSDL::GetGLTextureParamEnum(eTextureParam aType)
	{
		switch(aType)
		{
		case eTextureParam_ColorFunc:		return GL_COMBINE_RGB_ARB;
		case eTextureParam_AlphaFunc:		return GL_COMBINE_ALPHA_ARB;
		case eTextureParam_ColorSource0:	return GL_SOURCE0_RGB_ARB;
		case eTextureParam_ColorSource1:	return GL_SOURCE1_RGB_ARB;
		case eTextureParam_ColorSource2:	return GL_SOURCE2_RGB_ARB;
		case eTextureParam_AlphaSource0:	return GL_SOURCE0_ALPHA_ARB;
		case eTextureParam_AlphaSource1:	return GL_SOURCE1_ALPHA_ARB;
		case eTextureParam_AlphaSource2:	return GL_SOURCE2_ALPHA_ARB;
		case eTextureParam_ColorOp0:		return GL_OPERAND0_RGB_ARB;
		case eTextureParam_ColorOp1:		return GL_OPERAND1_RGB_ARB;
		case eTextureParam_ColorOp2:		return GL_OPERAND2_RGB_ARB;
		case eTextureParam_AlphaOp0:		return GL_OPERAND0_ALPHA_ARB;
		case eTextureParam_AlphaOp1:		return GL_OPERAND1_ALPHA_ARB;
		case eTextureParam_AlphaOp2:		return GL_OPERAND2_ALPHA_ARB;
		case eTextureParam_ColorScale:		return GL_RGB_SCALE_ARB;
		case eTextureParam_AlphaScale:		return GL_ALPHA_SCALE;
		}
		return 0;
	}

	//-----------------------------------------------------------------------

	GLenum cLowLevelGraphicsSDL::GetGLTextureOpEnum(eTextureOp aType)
	{
		switch(aType)
		{
		case eTextureOp_Color:			return GL_SRC_COLOR;
		case eTextureOp_OneMinusColor:	return GL_ONE_MINUS_SRC_COLOR;
		case eTextureOp_Alpha:			return GL_SRC_ALPHA;
		case eTextureOp_OneMinusAlpha:	return GL_ONE_MINUS_SRC_ALPHA;
	}
		return 0;
	}

	//-----------------------------------------------------------------------

	GLenum cLowLevelGraphicsSDL::GetGLTextureSourceEnum(eTextureSource aType)
	{
		switch(aType)
		{
		case eTextureSource_Texture:	return GL_TEXTURE;
		case eTextureSource_Constant:	return GL_CONSTANT_ARB;
		case eTextureSource_Primary:	return GL_PRIMARY_COLOR_ARB;
		case eTextureSource_Previous:	return GL_PREVIOUS_ARB;
		}
		return 0;
	}
	//-----------------------------------------------------------------------

	GLenum cLowLevelGraphicsSDL::GetGLTextureTargetEnum(eTextureTarget aType)
	{
		switch(aType)
		{
		case eTextureTarget_1D:		return GL_TEXTURE_1D;
		case eTextureTarget_2D:		return GL_TEXTURE_2D;
		case eTextureTarget_Rect:
			{
				return GL_TEXTURE_RECTANGLE_ARB;
			}
		case eTextureTarget_CubeMap:	return GL_TEXTURE_CUBE_MAP_ARB;
		case eTextureTarget_3D:		return GL_TEXTURE_3D;
		}
		return 0;
	}

	//-----------------------------------------------------------------------

	GLenum cLowLevelGraphicsSDL::GetGLTextureFuncEnum(eTextureFunc aType)
	{
		switch(aType)
		{
		case eTextureFunc_Modulate:		return GL_MODULATE;
		case eTextureFunc_Replace:		return GL_REPLACE;
		case eTextureFunc_Add:			return GL_ADD;
		case eTextureFunc_Substract:	return GL_SUBTRACT_ARB;
		case eTextureFunc_AddSigned:	return GL_ADD_SIGNED_ARB;
		case eTextureFunc_Interpolate:	return GL_INTERPOLATE_ARB;
		case eTextureFunc_Dot3RGB:		return GL_DOT3_RGB_ARB;
		case eTextureFunc_Dot3RGBA:		return GL_DOT3_RGBA_ARB;
		}
		return 0;
	}

	//-----------------------------------------------------------------------
	GLenum cLowLevelGraphicsSDL::GetGLDepthTestFuncEnum(eDepthTestFunc aType)
	{
		switch(aType)
		{
		case eDepthTestFunc_Never:			return GL_NEVER;
		case eDepthTestFunc_Less:				return GL_LESS;
		case eDepthTestFunc_LessOrEqual:		return GL_LEQUAL;
		case eDepthTestFunc_Greater:			return GL_GREATER;
		case eDepthTestFunc_GreaterOrEqual:	return GL_GEQUAL;
		case eDepthTestFunc_Equal:			return GL_EQUAL;
		case eDepthTestFunc_NotEqual:			return GL_NOTEQUAL;
		case eDepthTestFunc_Always:			return GL_ALWAYS;
		}
		return 0;
	}

	//-----------------------------------------------------------------------

	GLenum cLowLevelGraphicsSDL::GetGLAlphaTestFuncEnum(eAlphaTestFunc aType)
	{
		switch(aType)
		{
		case eAlphaTestFunc_Never:			return GL_NEVER;
		case eAlphaTestFunc_Less:				return GL_LESS;
		case eAlphaTestFunc_LessOrEqual:		return GL_LEQUAL;
		case eAlphaTestFunc_Greater:			return GL_GREATER;
		case eAlphaTestFunc_GreaterOrEqual:	return GL_GEQUAL;
		case eAlphaTestFunc_Equal:			return GL_EQUAL;
		case eAlphaTestFunc_NotEqual:			return GL_NOTEQUAL;
		case eAlphaTestFunc_Always:			return GL_ALWAYS;
		}
		return 0;
	}

	//-----------------------------------------------------------------------

	GLenum cLowLevelGraphicsSDL::GetGLStencilFuncEnum(eStencilFunc aType)
	{
		switch(aType)
		{
		case eStencilFunc_Never:			return GL_NEVER;
		case eStencilFunc_Less:				return GL_LESS;
		case eStencilFunc_LessOrEqual:		return GL_LEQUAL;
		case eStencilFunc_Greater:			return GL_GREATER;
		case eStencilFunc_GreaterOrEqual:	return GL_GEQUAL;
		case eStencilFunc_Equal:			return GL_EQUAL;
		case eStencilFunc_NotEqual:			return GL_NOTEQUAL;
		case eStencilFunc_Always:			return GL_ALWAYS;
		}
		return 0;
	}

	//-----------------------------------------------------------------------

	GLenum cLowLevelGraphicsSDL::GetGLStencilOpEnum(eStencilOp aType)
	{
		switch(aType)
		{
		case eStencilOp_Keep:			return GL_KEEP;
		case eStencilOp_Zero:			return GL_ZERO;
		case eStencilOp_Replace:		return GL_REPLACE;
		case eStencilOp_Increment:		return GL_INCR;
		case eStencilOp_Decrement:		return GL_DECR;
		case eStencilOp_Invert:			return GL_INVERT;
		case eStencilOp_IncrementWrap:	return GL_INCR_WRAP_EXT;
		case eStencilOp_DecrementWrap:	return GL_DECR_WRAP_EXT;
		}
		return 0;
	}

	//-----------------------------------------------------------------------


	void cLowLevelGraphicsSDL::SetMatrixMode(eMatrix mType)
	{
		switch(mType)
		{
			case eMatrix_ModelView: glMatrixMode(GL_MODELVIEW);break;
			case eMatrix_Projection: glMatrixMode(GL_PROJECTION); break;
			case eMatrix_Texture: glMatrixMode(GL_TEXTURE); break;
		}
	}

	//-----------------------------------------------------------------------

}
