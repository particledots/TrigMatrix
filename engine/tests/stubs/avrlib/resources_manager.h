#pragma once
#include "avrlib/base.h"
namespace avrlib
{
    template <const prog_char* const* Strings, const prog_uint16_t* const* Tables> struct ResourcesTables {};
    template <class Id, class Tables> struct ResourcesManager {};
}
