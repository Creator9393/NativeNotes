#pragma once
#define NN_VERSION_NUMERIC 0,8,0,0
#define NN_VERSION_TEXT "0.8.0-beta.1"
#define NN_WIDEN_IMPL(text) L##text
#define NN_WIDEN(text) NN_WIDEN_IMPL(text)
