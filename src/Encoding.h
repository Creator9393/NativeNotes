#pragma once
#include <windows.h>
#include <string>
#include "Documents.h"
bool decodeDocumentText(const std::string& input,std::string& contents,TextEncoding& encoding,bool& binary);
bool encodeDocumentText(const std::string& contents,TextEncoding encoding,std::string& output);
bool decodeDocumentTextAs(const std::string& input,TextEncoding encoding,std::string& contents);
const wchar_t* encodingDisplayName(TextEncoding encoding);
HMENU createEncodingMenu();
void updateEncodingMenuChecks();
bool reopenCurrentAs(TextEncoding encoding,bool confirmDirty=true);
bool convertCurrentEncoding(TextEncoding encoding,bool confirmLossy=true);
extern const TextEncoding encodingChoices[6];
