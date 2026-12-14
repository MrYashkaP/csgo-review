#pragma once
#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <vector>
#include <cstdint>
namespace skeet::ui {
enum class LuaTokenKind { keyword, string, comment, number, builtin };
struct LuaToken {std::size_t begin,length;LuaTokenKind kind;};
struct LuaSyntaxLine {std::u16string text;std::vector<LuaToken> tokens;};
inline std::uint32_t lua_token_color(LuaTokenKind kind){
 switch(kind){case LuaTokenKind::keyword:return 0xffdec0ba;case LuaTokenKind::string:return 0xffa8cca0;case LuaTokenKind::comment:return 0xff888b79;case LuaTokenKind::number:return 0xff8ac9e7;case LuaTokenKind::builtin:return 0xffe6c38a;}return 0xffeeeeee;
}
inline std::vector<LuaSyntaxLine> highlight_lua(std::u16string_view source){
 std::vector<LuaSyntaxLine> lines;int long_equals=-1;bool long_comment=false;
 const auto letter=[](char16_t c){return (c>=u'a'&&c<=u'z')||(c>=u'A'&&c<=u'Z')||c==u'_'||c>=128;};
 const auto digit=[](char16_t c){return c>=u'0'&&c<=u'9';};
 const auto bracket=[](std::u16string_view s,std::size_t pos,char16_t c)->int{
  if(pos>=s.size()||s[pos]!=c)return -1;auto i=pos+1;while(i<s.size()&&s[i]==u'=')++i;return i<s.size()&&s[i]==c?int(i-pos-1):-1;
 };
 for(std::size_t begin=0;;){
  const auto end=source.find(u'\n',begin);auto value=source.substr(begin,end==source.npos?source.size()-begin:end-begin);
  if(!value.empty()&&value.back()==u'\r')value.remove_suffix(1);
  LuaSyntaxLine line{std::u16string(value),{}};const auto text=std::u16string_view(line.text);
  for(std::size_t i=0;i<text.size();){
   if(long_equals>=0){auto last=i;while(last<text.size()&&bracket(text,last,u']')!=long_equals)++last;
    const auto stop=last<text.size()?last+std::size_t(long_equals)+2:text.size();line.tokens.push_back({i,stop-i,long_comment?LuaTokenKind::comment:LuaTokenKind::string});i=stop;if(last<text.size())long_equals=-1;continue;}
   if(text[i]==u'-'&&i+1<text.size()&&text[i+1]==u'-'){
    const auto count=bracket(text,i+2,u'[');if(count>=0){long_equals=count;long_comment=true;line.tokens.push_back({i,std::size_t(count)+4,LuaTokenKind::comment});i+=std::size_t(count)+4;continue;}
    line.tokens.push_back({i,text.size()-i,LuaTokenKind::comment});break;
   }
   const auto count=bracket(text,i,u'[');if(count>=0){long_equals=count;long_comment=false;line.tokens.push_back({i,std::size_t(count)+2,LuaTokenKind::string});i+=std::size_t(count)+2;continue;}
   if(text[i]==u'\''||text[i]==u'"'){
    const auto first=i;const auto quote=text[i++];while(i<text.size()){if(text[i]==u'\\'){i=std::min(text.size(),i+2);continue;}if(text[i++]==quote)break;}line.tokens.push_back({first,i-first,LuaTokenKind::string});continue;
   }
   if(letter(text[i])){
    const auto first=i++;while(i<text.size()&&(letter(text[i])||digit(text[i])))++i;const auto word=text.substr(first,i-first);
    constexpr std::array<std::u16string_view,22> words{u"and",u"break",u"do",u"else",u"elseif",u"end",u"false",u"for",u"function",u"goto",u"if",u"in",u"local",u"nil",u"not",u"or",u"repeat",u"return",u"then",u"true",u"until",u"while"};
    constexpr std::array<std::u16string_view,15> builtins{u"ui",u"client",u"entity",u"globals",u"renderer",u"math",u"string",u"table",u"require",u"pairs",u"ipairs",u"pcall",u"type",u"tonumber",u"tostring"};
    if(std::find(words.begin(),words.end(),word)!=words.end())line.tokens.push_back({first,i-first,LuaTokenKind::keyword});
    else if(std::find(builtins.begin(),builtins.end(),word)!=builtins.end())line.tokens.push_back({first,i-first,LuaTokenKind::builtin});continue;
   }
   if(digit(text[i])){
    const auto first=i++;while(i<text.size()){
     const auto c=text[i];const bool exponent=(c==u'+'||c==u'-')&&i>first&&(text[i-1]==u'e'||text[i-1]==u'E'||text[i-1]==u'p'||text[i-1]==u'P');
     if(digit(c)||(c>=u'a'&&c<=u'f')||(c>=u'A'&&c<=u'F')||c==u'x'||c==u'X'||c==u'p'||c==u'P'||exponent){++i;continue;}
     if(c==u'.'&&!(i+1<text.size()&&text[i+1]==u'.')){++i;continue;}break;
    }line.tokens.push_back({first,i-first,LuaTokenKind::number});continue;
   }++i;
  }
  lines.push_back(std::move(line));if(end==source.npos)break;begin=end+1;
 }
 return lines;
}
}
