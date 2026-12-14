#include "skeet/menu/lua_workspace.hpp"
#include "skeet/menu/lua_editor.hpp"
#include <algorithm>
#include <fstream>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
namespace skeet::ui {
bool workspace_script_name_valid(std::u16string_view name) noexcept {
    if(name.empty() || name==u"." || name==u".." || name.front()==u'*') return false;
    return name.find_first_of(u"\\/:*?\"<>|\0",0,10)==std::u16string_view::npos;
}
Rectangle workspace_dock_bounds(Rectangle main, Point screen, int requested, float scale) {
    const int gap=std::max(6,int(12*scale)), minimum=std::max(150,int(180*scale));
    if(screen.x<32 || screen.y<180) return {0,0,0,0};
    const int right_start=std::clamp(main.x+main.width+gap,8,screen.x-8);
    const int left_end=std::clamp(main.x-gap,8,screen.x-8);
    const int right=screen.x-right_start-8;
    const int left=left_end-8;
    const bool use_right=right>=minimum || right>=left;
    const int room=use_right?right:left;
    if(room<minimum || screen.y<180) return {0,0,0,0};
    const int width=std::clamp(requested,minimum,room);
    return {use_right?right_start:left_end-width,
            std::clamp(main.y,8,std::max(8,screen.y-180)),width,
            std::min(std::max(180,main.height),screen.y-std::clamp(main.y,8,std::max(8,screen.y-180))-8)};
}
static std::u16string decode(std::string_view input) {
    if(input.empty()) return {};
    const int count=MultiByteToWideChar(CP_UTF8,0,input.data(),int(input.size()),nullptr,0);
    std::u16string text(std::max(0,count),u' ');
    if(count) MultiByteToWideChar(CP_UTF8,0,input.data(),int(input.size()),reinterpret_cast<wchar_t*>(text.data()),count);
    if(!text.empty() && text.front()==0xfeff) text.erase(text.begin());
    return text;
}
static void populate(LuaSourceDocument& doc,const std::string& bytes) {
    doc.original_bytes=bytes;doc.utf8_bom=bytes.starts_with("\xef\xbb\xbf");
    doc.crlf=bytes.find("\r\n")!=std::string::npos;
    doc.text=LuaTextEditor::normalize(decode(bytes));doc.lines.clear();doc.features.clear();
    std::u16string line;
    const auto finish=[&] {
        auto first=line.find_first_not_of(u" \t");
        if(first!=std::u16string::npos && line.compare(first,12,u"-- @feature ")==0 && doc.features.size()<64)
            doc.features.push_back(line.substr(first+12,160));
        doc.lines.push_back(line);line.clear();
    };
    for(char16_t c:doc.text) {
        if(c==u'\n') finish();
        else if(c==u'\t') line.append(4,u' ');
        else line.push_back(c<32?u' ':c);
    }
    if(!line.empty() || doc.lines.empty()) finish();
}
LuaSourceDocument read_workspace_source(const std::filesystem::path& directory,
                                       std::u16string_view name,std::size_t limit) {
    LuaSourceDocument doc;
    if(!workspace_script_name_valid(name)) {doc.message=u"Source unavailable for this module.";return doc;}
    const std::filesystem::path filename(std::u16string(name)+u".lua");
    std::ifstream file;
    for(const auto& candidate : {directory/filename,directory/u"lua"/filename}) {
        file.open(candidate,std::ios::binary);
        if(file) {doc.path=std::filesystem::absolute(candidate).u16string();break;}
        file.clear();
    }
    if(!file) {doc.message=u"Source file not found. Refresh after saving it.";return doc;}
    limit=std::clamp<std::size_t>(limit,1,512*1024);
    std::string bytes(limit+1,'\0');file.read(bytes.data(),std::streamsize(bytes.size()));
    bytes.resize(std::size_t(file.gcount()));
    if(bytes.size()>limit) {bytes.resize(limit);doc.truncated=true;}
    if(bytes.find('\0')!=std::string::npos) {doc.message=u"This file is binary; no text preview available.";return doc;}
    doc.editable=!doc.truncated && (bytes.empty() || MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,bytes.data(),int(bytes.size()),nullptr,0)>0);
    populate(doc,bytes);
    doc.message=doc.truncated?u"Preview limited to 512 KB; editing unavailable.":doc.editable?u"Source preview - choose Edit to change it.":u"Invalid UTF-8; read-only preview.";
    return doc;
}
bool save_workspace_source(LuaSourceDocument& doc,std::u16string_view text,std::u16string& error) {
    error.clear();
    if(!doc.editable || doc.truncated || doc.path.empty()){error=u"This source cannot be edited safely.";return false;}
    const auto normalized=LuaTextEditor::normalize(text);
    if(normalized.find(u'\0')!=std::u16string::npos){error=u"NUL characters cannot be saved in Lua source.";return false;}
    std::u16string file_text;
    for(auto c:normalized){if(c==u'\n' && doc.crlf)file_text+=u'\r';file_text+=c;}
    const int count=file_text.empty()?0:WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,reinterpret_cast<const wchar_t*>(file_text.data()),int(file_text.size()),nullptr,0,nullptr,nullptr);
    if(!file_text.empty() && count<=0){error=u"Invalid Unicode in the editor.";return false;}
    std::string bytes(doc.utf8_bom?"\xef\xbb\xbf":"");
    const auto offset=bytes.size();bytes.resize(offset+std::size_t(count));
    if(count)WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,reinterpret_cast<const wchar_t*>(file_text.data()),int(file_text.size()),bytes.data()+offset,count,nullptr,nullptr);
    if(bytes.size()>512*1024){error=u"Source exceeds the 512 KB editor limit.";return false;}
    const std::filesystem::path path(doc.path);
    const auto matches=[&] {
        std::ifstream current(path,std::ios::binary|std::ios::ate);
        if(!current || current.tellg()!=std::streamoff(doc.original_bytes.size()))return false;
        std::string existing(doc.original_bytes.size(),'\0');current.seekg(0);
        if(!existing.empty())current.read(existing.data(),std::streamsize(existing.size()));
        return (existing.empty() || bool(current)) && existing==doc.original_bytes;
    };
    if(!matches()){error=u"File changed outside the editor. Cancel and refresh before saving.";return false;}
    if(bytes==doc.original_bytes)return true;
    static LONG serial=0;
    const auto suffix=L".workspace-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64())+L"-"+std::to_wstring(InterlockedIncrement(&serial));
    const std::filesystem::path temporary(path.wstring()+suffix+L".tmp"),backup(path.wstring()+suffix+L".bak");
    HANDLE file=CreateFileW(temporary.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE){error=u"Could not create the temporary save file.";return false;}
    DWORD written=0;const bool wrote=WriteFile(file,bytes.data(),DWORD(bytes.size()),&written,nullptr)!=0 && written==bytes.size() && FlushFileBuffers(file)!=0;
    CloseHandle(file);
    if(!wrote || !matches()){DeleteFileW(temporary.c_str());error=wrote?u"File changed during save; previous file kept.":u"Writing the temporary file failed; previous file kept.";return false;}
    if(!ReplaceFileW(path.c_str(),temporary.c_str(),backup.c_str(),0,nullptr,nullptr)) {
        const auto code=GetLastError();DeleteFileW(temporary.c_str());
        const auto number=std::to_string(code);error=u"Save failed (Windows "+std::u16string(number.begin(),number.end())+u"). Editor text kept.";return false;
    }
    populate(doc,bytes);doc.last_backup=backup.u16string();doc.message=u"Saved. Reload the script separately to run changes.";
    return true;
}
}
