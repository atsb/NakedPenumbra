#ifdef PENUMBRA_CMAKE_BUILD
#include "AngelScriptVersionCheck.h"
#include <cassert>
#include <cstring>
#include <new>
#include <sstream>
#include <string>

namespace {
using String = std::string;

class cPenumbraStringFactory : public asIStringFactory
{
public:
    const void* GetStringConstant(const char* data, asUINT length) override
    {
        return new String(data ? data : "", data ? length : 0);
    }

    int ReleaseStringConstant(const void* str) override
    {
        delete static_cast<const String*>(str);
        return 0;
    }

    int GetRawStringData(const void* str, char* data, asUINT* length) const override
    {
        if (!str) return asINVALID_ARG;
        const String& value = *static_cast<const String*>(str);
        const asUINT required = static_cast<asUINT>(value.size());
        if (length)
        {
            const asUINT capacity = data ? *length : 0;
            *length = required;
            if (data && capacity < required) return asERROR;
        }
        if (data && required) std::memcpy(data, value.data(), required);
        return 0;
    }
};

cPenumbraStringFactory gPenumbraStringFactory;

static void ConstructString(String* self) { new (self) String(); }
static void CopyConstructString(const String& other, String* self) { new (self) String(other); }
static void DestructString(String* self) { self->~String(); }
static asUINT StringLength(const String& value) { return static_cast<asUINT>(value.size()); }
static String& AssignString(String& self, const String& rhs) { self = rhs; return self; }
static String& AddAssignString(String& self, const String& rhs) { self += rhs; return self; }
static bool StringEquals(const String& lhs, const String& rhs) { return lhs == rhs; }
static int StringCompare(const String& lhs, const String& rhs) { return lhs.compare(rhs); }
static String AddString(const String& lhs, const String& rhs) { return lhs + rhs; }

template<class T> static String FormatValue(const T& value)
{
    std::ostringstream stream;
    stream << value;
    return stream.str();
}
template<class T> static String& AssignValue(String& self, const T& value)
{
    self = FormatValue(value);
    return self;
}
template<class T> static String& AddAssignValue(String& self, const T& value)
{
    self += FormatValue(value);
    return self;
}
template<class T> static String AddValue(const String& self, const T& value)
{
    return self + FormatValue(value);
}

static String& AssignDouble(String& self, double value) { return AssignValue(self, value); }
static String& AssignFloat(String& self, float value) { return AssignValue(self, value); }
static String& AssignInt(String& self, int value) { return AssignValue(self, value); }
static String& AssignUInt(String& self, unsigned int value) { return AssignValue(self, value); }
static String& AddAssignDouble(String& self, double value) { return AddAssignValue(self, value); }
static String& AddAssignFloat(String& self, float value) { return AddAssignValue(self, value); }
static String& AddAssignInt(String& self, int value) { return AddAssignValue(self, value); }
static String& AddAssignUInt(String& self, unsigned int value) { return AddAssignValue(self, value); }
static String AddDouble(const String& self, double value) { return AddValue(self, value); }
static String AddFloat(const String& self, float value) { return AddValue(self, value); }
static String AddInt(const String& self, int value) { return AddValue(self, value); }
static String AddUInt(const String& self, unsigned int value) { return AddValue(self, value); }
}

void RegisterStdString(asIScriptEngine* engine)
{
    if (!engine) return;
    /* Older HPL scripts use "bits" as an unsigned integer alias. Newer
       AngelScript releases no longer expose it as a primitive keyword. */
    if (engine->GetTypeIdByDecl("bits") < 0)
        engine->RegisterTypedef("bits", "uint");

    int r = engine->RegisterObjectType("string", static_cast<int>(sizeof(std::string)),
        asOBJ_VALUE | asOBJ_APP_CLASS_CDAK);
    assert(r >= 0);

    r = engine->RegisterObjectBehaviour("string", asBEHAVE_CONSTRUCT, "void f()",
        asFUNCTION(ConstructString), asCALL_CDECL_OBJLAST); assert(r >= 0);
    r = engine->RegisterObjectBehaviour("string", asBEHAVE_CONSTRUCT, "void f(const string &in)",
        asFUNCTION(CopyConstructString), asCALL_CDECL_OBJLAST); assert(r >= 0);
    r = engine->RegisterObjectBehaviour("string", asBEHAVE_DESTRUCT, "void f()",
        asFUNCTION(DestructString), asCALL_CDECL_OBJLAST); assert(r >= 0);
    r = engine->RegisterStringFactory("string", &gPenumbraStringFactory); assert(r >= 0);

    r = engine->RegisterObjectMethod("string", "uint length() const",
        asFUNCTION(StringLength), asCALL_CDECL_OBJFIRST); assert(r >= 0);
    r = engine->RegisterObjectMethod("string", "string &opAssign(const string &in)",
        asFUNCTION(AssignString), asCALL_CDECL_OBJFIRST); assert(r >= 0);
    r = engine->RegisterObjectMethod("string", "string &opAddAssign(const string &in)",
        asFUNCTION(AddAssignString), asCALL_CDECL_OBJFIRST); assert(r >= 0);
    r = engine->RegisterObjectMethod("string", "bool opEquals(const string &in) const",
        asFUNCTION(StringEquals), asCALL_CDECL_OBJFIRST); assert(r >= 0);
    r = engine->RegisterObjectMethod("string", "int opCmp(const string &in) const",
        asFUNCTION(StringCompare), asCALL_CDECL_OBJFIRST); assert(r >= 0);
    r = engine->RegisterObjectMethod("string", "string opAdd(const string &in) const",
        asFUNCTION(AddString), asCALL_CDECL_OBJFIRST); assert(r >= 0);

#define PENUMBRA_REGISTER_NUMERIC_STRING_OPS(TYPE, NAME) \
    r = engine->RegisterObjectMethod("string", "string &opAssign(" NAME ")", \
        asFUNCTION(Assign##TYPE), asCALL_CDECL_OBJFIRST); assert(r >= 0); \
    r = engine->RegisterObjectMethod("string", "string &opAddAssign(" NAME ")", \
        asFUNCTION(AddAssign##TYPE), asCALL_CDECL_OBJFIRST); assert(r >= 0); \
    r = engine->RegisterObjectMethod("string", "string opAdd(" NAME ") const", \
        asFUNCTION(Add##TYPE), asCALL_CDECL_OBJFIRST); assert(r >= 0)

    PENUMBRA_REGISTER_NUMERIC_STRING_OPS(Double, "double");
    PENUMBRA_REGISTER_NUMERIC_STRING_OPS(Float, "float");
    PENUMBRA_REGISTER_NUMERIC_STRING_OPS(Int, "int");
    PENUMBRA_REGISTER_NUMERIC_STRING_OPS(UInt, "uint");
#undef PENUMBRA_REGISTER_NUMERIC_STRING_OPS
}
#else
#include <assert.h>
#include <sstream>
#include "Implementation/stdstring.h"
using namespace std;

static string StringFactory(asUINT length, const char *s)
{
	return string(s);
}

static void ConstructString(string *thisPointer)
{
	new(thisPointer) string();
}

static void DestructString(string *thisPointer)
{
	thisPointer->~string();
}

static string &AssignBitsToString(unsigned int i, string &dest)
{
	ostringstream stream;
	stream << hex << i;
	dest = stream.str();
	return dest;
}

static string &AddAssignBitsToString(unsigned int i, string &dest)
{
	ostringstream stream;
	stream << hex << i;
	dest += stream.str();
	return dest;
}

static string AddStringBits(string &str, unsigned int i)
{
	ostringstream stream;
	stream << hex << i;
	str += stream.str();
	return str;
}

static string AddBitsString(unsigned int i, string &str)
{
	ostringstream stream;
	stream << hex << i;
	return stream.str() + str;
}

static string &AssignUIntToString(unsigned int i, string &dest)
{
	ostringstream stream;
	stream << i;
	dest = stream.str();
	return dest;
}

static string &AddAssignUIntToString(unsigned int i, string &dest)
{
	ostringstream stream;
	stream << i;
	dest += stream.str();
	return dest;
}

static string AddStringUInt(string &str, unsigned int i)
{
	ostringstream stream;
	stream << i;
	str += stream.str();
	return str;
}

static string AddIntString(int i, string &str)
{
	ostringstream stream;
	stream << i;
	return stream.str() + str;
}

static string &AssignIntToString(int i, string &dest)
{
	ostringstream stream;
	stream << i;
	dest = stream.str();
	return dest;
}

static string &AddAssignIntToString(int i, string &dest)
{
	ostringstream stream;
	stream << i;
	dest += stream.str();
	return dest;
}

static string AddStringInt(string &str, int i)
{
	ostringstream stream;
	stream << i;
	str += stream.str();
	return str;
}

static string AddUIntString(unsigned int i, string &str)
{
	ostringstream stream;
	stream << i;
	return stream.str() + str;
}

static string &AssignDoubleToString(double f, string &dest)
{
	ostringstream stream;
	stream << f;
	dest = stream.str();
	return dest;
}

static string &AddAssignDoubleToString(double f, string &dest)
{
	ostringstream stream;
	stream << f;
	dest += stream.str();
	return dest;
}

static string AddStringDouble(string &str, double f)
{
	ostringstream stream;
	stream << f;
	str += stream.str();
	return str;
}

static string AddDoubleString(double f, string &str)
{
	ostringstream stream;
	stream << f;
	return stream.str() + str;
}

void RegisterStdString(asIScriptEngine *engine)
{
	int r;

	// Register the bstr type
	r = engine->RegisterObjectType("string", sizeof(string), asOBJ_CLASS_CDA); assert( r >= 0 );

	// Register the bstr factory
	r = engine->RegisterStringFactory("string", asFUNCTION(StringFactory), asCALL_CDECL); assert( r >= 0 );

	// Register the object operator overloads
	r = engine->RegisterObjectBehaviour("string", asBEHAVE_CONSTRUCT,  "void f()",              asFUNCTION(ConstructString), asCALL_CDECL_OBJLAST); assert( r >= 0 );
	r = engine->RegisterObjectBehaviour("string", asBEHAVE_DESTRUCT,   "void f()",              asFUNCTION(DestructString),  asCALL_CDECL_OBJLAST); assert( r >= 0 );
	r = engine->RegisterObjectBehaviour("string", asBEHAVE_ASSIGNMENT, "string &f(string &in)", asMETHODPR(string, operator =, (const string&), string&), asCALL_THISCALL); assert( r >= 0 );
	r = engine->RegisterObjectBehaviour("string", asBEHAVE_ADD_ASSIGN, "string &f(string &in)", asMETHODPR(string, operator+=, (const string&), string&), asCALL_THISCALL); assert( r >= 0 );

	// Register the global operator overloads
	r = engine->RegisterGlobalBehaviour(asBEHAVE_EQUAL,       "bool f(string &in, string &in)", asFUNCTIONPR(operator==, (const string &, const string &), bool), asCALL_CDECL); assert( r >= 0 );
	r = engine->RegisterGlobalBehaviour(asBEHAVE_NOTEQUAL,    "bool f(string &in, string &in)", asFUNCTIONPR(operator!=, (const string &, const string &), bool), asCALL_CDECL); assert( r >= 0 );
	r = engine->RegisterGlobalBehaviour(asBEHAVE_LEQUAL,      "bool f(string &in, string &in)", asFUNCTIONPR(operator<=, (const string &, const string &), bool), asCALL_CDECL); assert( r >= 0 );
	r = engine->RegisterGlobalBehaviour(asBEHAVE_GEQUAL,      "bool f(string &in, string &in)", asFUNCTIONPR(operator>=, (const string &, const string &), bool), asCALL_CDECL); assert( r >= 0 );
	r = engine->RegisterGlobalBehaviour(asBEHAVE_LESSTHAN,    "bool f(string &in, string &in)", asFUNCTIONPR(operator <, (const string &, const string &), bool), asCALL_CDECL); assert( r >= 0 );
	r = engine->RegisterGlobalBehaviour(asBEHAVE_GREATERTHAN, "bool f(string &in, string &in)", asFUNCTIONPR(operator >, (const string &, const string &), bool), asCALL_CDECL); assert( r >= 0 );
	r = engine->RegisterGlobalBehaviour(asBEHAVE_ADD,         "string f(string &in, string &in)", asFUNCTIONPR(operator +, (const string &, const string &), string), asCALL_CDECL); assert( r >= 0 );

	// Register the object methods
	r = engine->RegisterObjectMethod("string", "uint length()", asMETHOD(string,size), asCALL_THISCALL); assert( r >= 0 );

	// Automatic conversion from values
	r = engine->RegisterObjectBehaviour("string", asBEHAVE_ASSIGNMENT, "string &f(double)", asFUNCTION(AssignDoubleToString), asCALL_CDECL_OBJLAST); assert( r >= 0 );
	r = engine->RegisterObjectBehaviour("string", asBEHAVE_ADD_ASSIGN, "string &f(double)", asFUNCTION(AddAssignDoubleToString), asCALL_CDECL_OBJLAST); assert( r >= 0 );
	r = engine->RegisterGlobalBehaviour(asBEHAVE_ADD,         "string f(string &in, double)", asFUNCTION(AddStringDouble), asCALL_CDECL); assert( r >= 0 );
	r = engine->RegisterGlobalBehaviour(asBEHAVE_ADD,         "string f(double, string &in)", asFUNCTION(AddDoubleString), asCALL_CDECL); assert( r >= 0 );

	r = engine->RegisterObjectBehaviour("string", asBEHAVE_ASSIGNMENT, "string &f(int)", asFUNCTION(AssignIntToString), asCALL_CDECL_OBJLAST); assert( r >= 0 );
	r = engine->RegisterObjectBehaviour("string", asBEHAVE_ADD_ASSIGN, "string &f(int)", asFUNCTION(AddAssignIntToString), asCALL_CDECL_OBJLAST); assert( r >= 0 );
	r = engine->RegisterGlobalBehaviour(asBEHAVE_ADD,         "string f(string &in, int)", asFUNCTION(AddStringInt), asCALL_CDECL); assert( r >= 0 );
	r = engine->RegisterGlobalBehaviour(asBEHAVE_ADD,         "string f(int, string &in)", asFUNCTION(AddIntString), asCALL_CDECL); assert( r >= 0 );

	r = engine->RegisterObjectBehaviour("string", asBEHAVE_ASSIGNMENT, "string &f(uint)", asFUNCTION(AssignUIntToString), asCALL_CDECL_OBJLAST); assert( r >= 0 );
	r = engine->RegisterObjectBehaviour("string", asBEHAVE_ADD_ASSIGN, "string &f(uint)", asFUNCTION(AddAssignUIntToString), asCALL_CDECL_OBJLAST); assert( r >= 0 );
	r = engine->RegisterGlobalBehaviour(asBEHAVE_ADD,         "string f(string &in, uint)", asFUNCTION(AddStringUInt), asCALL_CDECL); assert( r >= 0 );
	r = engine->RegisterGlobalBehaviour(asBEHAVE_ADD,         "string f(uint, string &in)", asFUNCTION(AddUIntString), asCALL_CDECL); assert( r >= 0 );

	r = engine->RegisterObjectBehaviour("string", asBEHAVE_ASSIGNMENT, "string &f(bits)", asFUNCTION(AssignBitsToString), asCALL_CDECL_OBJLAST); assert( r >= 0 );
	r = engine->RegisterObjectBehaviour("string", asBEHAVE_ADD_ASSIGN, "string &f(bits)", asFUNCTION(AddAssignBitsToString), asCALL_CDECL_OBJLAST); assert( r >= 0 );
	r = engine->RegisterGlobalBehaviour(asBEHAVE_ADD,         "string f(string &in, bits)", asFUNCTION(AddStringBits), asCALL_CDECL); assert( r >= 0 );
	r = engine->RegisterGlobalBehaviour(asBEHAVE_ADD,         "string f(bits, string &in)", asFUNCTION(AddBitsString), asCALL_CDECL); assert( r >= 0 );
}



#endif /* PENUMBRA_CMAKE_BUILD */
