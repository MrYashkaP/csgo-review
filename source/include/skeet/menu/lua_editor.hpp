#pragma once
#include <algorithm>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
namespace skeet::ui {
class LuaTextEditor {
    struct Snapshot {std::u16string text;std::size_t caret,anchor;};
    std::vector<Snapshot> undo_;
    std::u16string saved_;
    void remember(){if(undo_.size()==32)undo_.erase(undo_.begin());undo_.push_back({text,caret,anchor});}
    static bool low(char16_t c){return c>=0xdc00 && c<=0xdfff;}
    static bool high(char16_t c){return c>=0xd800 && c<=0xdbff;}
public:
    static constexpr std::size_t limit=512*1024;
    bool active=false;
    std::u16string text;
    std::size_t caret=0,anchor=0;
    bool dirty() const{return active && text!=saved_;}
    void begin(std::u16string value){text=std::move(value);saved_=text;caret=anchor=0;undo_.clear();active=true;}
    void cancel(){active=false;text.clear();saved_.clear();undo_.clear();caret=anchor=0;}
    void saved(){saved_=text;}
    std::pair<std::size_t,std::size_t> selection() const{return std::minmax(caret,anchor);}
    void position(std::size_t value,bool extend=false){caret=std::min(value,text.size());if(caret && caret<text.size() && low(text[caret]) && high(text[caret-1]))--caret;if(!extend)anchor=caret;}
    static std::u16string normalize(std::u16string_view value){std::u16string result;for(std::size_t i=0;i<value.size();++i){if(value[i]==u'\r'){result+=u'\n';if(i+1<value.size()&&value[i+1]==u'\n')++i;}else result+=value[i];}return result;}
    bool insert(std::u16string_view value){auto normalized=normalize(value);auto [a,b]=selection();if(text.size()-(b-a)+normalized.size()>limit)return false;if(a==b&&normalized.empty())return true;remember();text.replace(a,b-a,normalized);caret=anchor=a+normalized.size();return true;}
    void erase(bool backward){auto [a,b]=selection();if(a!=b){insert(u"");return;}if(backward && caret){anchor=caret-1;if(anchor && low(text[anchor])&&high(text[anchor-1]))--anchor;insert(u"");}else if(!backward && caret<text.size()){anchor=caret+1;if(anchor<text.size()&&high(text[caret])&&low(text[anchor]))++anchor;insert(u"");}}
    void step(int direction,bool extend){auto [a,b]=selection();if(!extend && a!=b){position(direction<0?a:b);return;}std::size_t next=caret;if(direction<0&&next){--next;if(next&&low(text[next])&&high(text[next-1]))--next;}else if(direction>0&&next<text.size()){if(high(text[next])&&next+1<text.size()&&low(text[next+1]))++next;++next;}position(next,extend);}
    std::pair<std::size_t,std::size_t> line_column() const{std::size_t line=0,start=0;for(std::size_t i=0;i<caret;++i)if(text[i]==u'\n'){++line;start=i+1;}return {line,caret-start};}
    std::vector<std::size_t> line_starts() const{std::vector<std::size_t> result{0};for(std::size_t i=0;i<text.size();++i)if(text[i]==u'\n')result.push_back(i+1);return result;}
    std::u16string_view line(std::size_t index,const std::vector<std::size_t>& starts) const{if(index>=starts.size())return {};const auto end=index+1<starts.size()?starts[index+1]-1:text.size();return std::u16string_view(text).substr(starts[index],end-starts[index]);}
    void vertical(int delta,bool extend){auto starts=line_starts();auto [row,column]=line_column();const auto target=std::size_t(std::clamp<long long>(static_cast<long long>(row)+delta,0,static_cast<long long>(starts.size()-1)));position(starts[target]+std::min(column,line(target,starts).size()),extend);}
    void edge(bool end,bool extend,bool whole=false){if(whole){position(end?text.size():0,extend);return;}auto starts=line_starts();auto [row,column]=line_column();(void)column;position(starts[row]+(end?line(row,starts).size():0),extend);}
    void select_all(){anchor=0;caret=text.size();}
    void undo(){if(undo_.empty())return;auto value=std::move(undo_.back());undo_.pop_back();text=std::move(value.text);caret=value.caret;anchor=value.anchor;}
};
}
