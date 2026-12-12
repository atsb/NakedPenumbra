/*
 * Central version guard for the vcpkg-managed AngelScript dependency.
 * The removed Engine/SDK copy was AngelScript 2.7.1 and lacks the module API
 * used by the modernized Penumbra script backend.
 */
#ifndef HPL_ANGELSCRIPT_VERSION_CHECK_H
#define HPL_ANGELSCRIPT_VERSION_CHECK_H

#include <angelscript.h>

#if !defined(ANGELSCRIPT_VERSION) || ANGELSCRIPT_VERSION < 23000
#error "NakedPenumbra requires AngelScript >= 2.30.0 from vcpkg; the legacy Engine/SDK header is not supported."
#endif

#endif /* HPL_ANGELSCRIPT_VERSION_CHECK_H */
