#pragma once
#include "ILexer.h"
#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

// Lexilla reads a byte-oriented UTF-8 document. The preview does not need a
// Scintilla window, undo history, folding display, or a copy of the user's editor.
class CodeLexerDocument final : public Scintilla::IDocument {
    const std::string& text;
    std::vector<Sci_Position> lines{0};
    std::vector<int> states,levels;
    Sci_Position styling{};
    int error{};
    unsigned char byte(Sci_Position position) const {
        return position>=0 && position<Length()?static_cast<unsigned char>(text[position]):0;
    }
public:
    std::vector<unsigned char> styles;
    explicit CodeLexerDocument(const std::string& input):text(input),styles(input.size()) {
        for(Sci_Position i=0;i<Length();++i) {
            if(byte(i)=='\n' || (byte(i)=='\r' && byte(i+1)!='\n')) lines.push_back(i+1);
        }
        states.resize(lines.size()); levels.resize(lines.size(),0x400);
    }
    int SCI_METHOD Version() const override { return Scintilla::dvRelease4; }
    void SCI_METHOD SetErrorStatus(int status) override { error=status; }
    bool succeeded() const { return error==0; }
    Sci_Position SCI_METHOD Length() const override { return static_cast<Sci_Position>(text.size()); }
    void SCI_METHOD GetCharRange(char* buffer,Sci_Position position,Sci_Position count) const override {
        if(count<=0) return;
        memset(buffer,0,static_cast<size_t>(count));
        if(position<0 || position>=Length()) return;
        memcpy(buffer,text.data()+position,static_cast<size_t>((std::min)(count,Length()-position)));
    }
    char SCI_METHOD StyleAt(Sci_Position position) const override {
        return position>=0 && position<Length()?static_cast<char>(styles[position]):0;
    }
    Sci_Position SCI_METHOD LineFromPosition(Sci_Position position) const override {
        return (std::upper_bound(lines.begin(),lines.end(),(std::max)(Sci_Position(0),position))-lines.begin())-1;
    }
    Sci_Position SCI_METHOD LineStart(Sci_Position line) const override {
        return line<=0?0:static_cast<size_t>(line)<lines.size()?lines[line]:Length();
    }
    Sci_Position SCI_METHOD LineEnd(Sci_Position line) const override {
        auto end=LineStart(line+1),start=LineStart(line);
        while(end>start && (byte(end-1)=='\n' || byte(end-1)=='\r')) --end;
        return end;
    }
    int SCI_METHOD GetLevel(Sci_Position line) const override {
        return line>=0 && static_cast<size_t>(line)<levels.size()?levels[line]:0x400;
    }
    int SCI_METHOD SetLevel(Sci_Position line,int level) override {
        const int previous=GetLevel(line);
        if(line>=0 && static_cast<size_t>(line)<levels.size()) levels[line]=level;
        return previous;
    }
    int SCI_METHOD GetLineState(Sci_Position line) const override {
        return line>=0 && static_cast<size_t>(line)<states.size()?states[line]:0;
    }
    int SCI_METHOD SetLineState(Sci_Position line,int state) override {
        const int previous=GetLineState(line);
        if(line>=0 && static_cast<size_t>(line)<states.size()) states[line]=state;
        return previous;
    }
    void SCI_METHOD StartStyling(Sci_Position position) override { styling=position; }
    bool SCI_METHOD SetStyleFor(Sci_Position count,char style) override {
        if(styling<0 || styling>Length() || count<0 || count>Length()-styling) return false;
        std::fill_n(styles.begin()+styling,count,static_cast<unsigned char>(style)); styling+=count; return true;
    }
    bool SCI_METHOD SetStyles(Sci_Position count,const char* values) override {
        if(styling<0 || styling>Length() || count<0 || count>Length()-styling) return false;
        if(count) memcpy(styles.data()+styling,values,static_cast<size_t>(count)); styling+=count; return true;
    }
    void SCI_METHOD DecorationSetCurrentIndicator(int) override {}
    void SCI_METHOD DecorationFillRange(Sci_Position,int,Sci_Position) override {}
    void SCI_METHOD ChangeLexerState(Sci_Position,Sci_Position) override {}
    int SCI_METHOD CodePage() const override { return 65001; }
    bool SCI_METHOD IsDBCSLeadByte(char) const override { return false; }
    const char* SCI_METHOD BufferPointer() override { return text.c_str(); }
    int SCI_METHOD GetLineIndentation(Sci_Position line) override {
        int indent=0;
        for(auto at=LineStart(line);at<Length();++at) {
            if(byte(at)==' ') ++indent;
            else if(byte(at)=='\t') indent=(indent/8+1)*8;
            else break;
        }
        return indent;
    }
    int SCI_METHOD GetCharacterAndWidth(Sci_Position position,Sci_Position* width) const override {
        auto lead=byte(position);
        const Sci_Position count=lead<0x80?1:lead>=0xf0&&lead<=0xf4?4:lead>=0xe0?3:lead>=0xc2?2:1;
        int character=count==1?lead:lead & (0x7f>>count);
        for(Sci_Position i=1;i<count;++i) {
            auto next=byte(position+i);
            if((next&0xc0)!=0x80) { if(width) *width=1; return 0xfffd; }
            character=(character<<6)|(next&0x3f);
        }
        if(width) *width=count;
        return character;
    }
    Sci_Position SCI_METHOD GetRelativePosition(Sci_Position position,Sci_Position offset) const override {
        while(offset>0) {
            if(position>=Length() || position<0) return -1;
            Sci_Position width=1; GetCharacterAndWidth(position,&width);
            position+=width; --offset;
        }
        while(offset<0) {
            if(position<=0 || position>Length()) return -1;
            --position;
            while(position>0 && (byte(position)&0xc0)==0x80) --position;
            ++offset;
        }
        return position;
    }
};
