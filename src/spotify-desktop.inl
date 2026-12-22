static bool parse_caption(const std::wstring &caption, Track &out) {
    const auto split=std::min({caption.find(L" - "),caption.find(L" \u2013 "),caption.find(L" \u2014 ")});
    if (!split || split == std::wstring::npos || split+3 >= caption.size()) return false;
    const auto artist = caption.substr(0,split);
    if (artist == L"Spotify" || artist == L"Spotify Premium" || artist == L"Spotify Free") return false;
    out = {};
    out.status = L"Spotify desktop";
    out.artist = artist;
    out.title = caption.substr(split+3);
    out.playing = true;
    return true;
}


// Read only Spotify's playback slider. A percentage alone cannot give remaining time.
static bool read_clock_pair(const std::wstring &text, Track &track) {
    int seconds[2]{};
    size_t n=0;
    for (size_t i=0;i<text.size() && n<2;) {
        if (!iswdigit(text[i])) { ++i; continue; }
        int minutes=0;
        while (i<text.size() && iswdigit(text[i]))
            minutes=std::min(10000,minutes*10+int(text[i++]-L'0'));
        if (i+2>=text.size() || text[i]!=L':' || !iswdigit(text[i+1]) || !iswdigit(text[i+2])) continue;
        int sec=(text[i+1]-L'0')*10+text[i+2]-L'0';
        if (sec>=60 || minutes>=10000 || (i+3<text.size() && text[i+3]==L':')) return false;
        seconds[n++]=minutes*60+sec;
        i+=3;
    }
    if (n!=2 || !seconds[1] || seconds[0]>seconds[1]) return false;
    track.duration=seconds[1];
    track.progress=double(seconds[0])/seconds[1];
    return true;
}

static std::wstring property_text(IUIAutomationElement *node, PROPERTYID key) {
    VARIANT v{};
    node->GetCurrentPropertyValue(key,&v);
    std::wstring value;
    if (v.vt==VT_BSTR && v.bstrVal) value=v.bstrVal;
    VariantClear(&v);
    return value;
}

static bool slider_time(IUIAutomationElement *node,Track &track) {
    auto name=property_text(node,UIA_NamePropertyId);
    std::transform(name.begin(),name.end(),name.begin(),[](wchar_t c){return std::towlower(c);});
    if (name.find(L"volume")!=std::wstring::npos) return false;
    for (auto key : {UIA_ValueValuePropertyId,UIA_AriaPropertiesPropertyId,UIA_NamePropertyId})
        if (read_clock_pair(property_text(node,key),track)) return true;
    if (name.find(L"seek")==std::wstring::npos && name.find(L"playback")==std::wstring::npos &&
        name.find(L"progress")==std::wstring::npos && name.find(L"position")==std::wstring::npos) return false;
    com_ptr<IUIAutomationRangeValuePattern> range;
    if (FAILED(node->GetCurrentPatternAs(UIA_RangeValuePatternId,guid_of<IUIAutomationRangeValuePattern>(),range.put_void())) || !range) return false;
    double max=0,pos=0;
    if (FAILED(range->get_CurrentMaximum(&max)) || FAILED(range->get_CurrentValue(&pos)) ||
        !(max>1 && max!=100 && pos>=0 && pos<=max && max<86400000)) return false;
    track.duration=max>=10000 ? max/1000 : max;
    track.progress=pos/max;
    return true;
}

struct SeekReader {
    com_ptr<IUIAutomation2> api;
    com_ptr<IUIAutomationElement> slider;
    HWND window{};
    unsigned retry{};
    void sample(HWND hwnd,Track &track) {
        if (window!=hwnd) { window=hwnd; slider=nullptr; retry=0; }
        if (slider && slider_time(slider.get(),track)) return;
        slider=nullptr;
        if (retry) { --retry; return; }
        retry=4;
        if (!api) {
            if (FAILED(CoCreateInstance(__uuidof(CUIAutomation8),nullptr,CLSCTX_INPROC_SERVER,
                                        __uuidof(IUIAutomation2),api.put_void()))) return;
            api->put_ConnectionTimeout(400);
            api->put_TransactionTimeout(400);
        }
        com_ptr<IUIAutomationElement> root;
        if (FAILED(api->ElementFromHandle(hwnd,root.put())) || !root) return;
        VARIANT v{}; v.vt=VT_I4; v.lVal=UIA_SliderControlTypeId;
        com_ptr<IUIAutomationCondition> condition;
        if (FAILED(api->CreatePropertyCondition(UIA_ControlTypePropertyId,v,condition.put()))) return;
        com_ptr<IUIAutomationElementArray> list;
        if (FAILED(root->FindAll(TreeScope_Descendants,condition.get(),list.put())) || !list) return;
        int count=0;
        list->get_Length(&count);
        for (int i=0;i<std::min(count,10);++i) {
            com_ptr<IUIAutomationElement> item;
            if (SUCCEEDED(list->GetElement(i,item.put())) && item && slider_time(item.get(),track)) {
                slider=item; retry=0; return;
            }
        }
    }
};


// Resolve Spotify's process IDs only on discovery. Once found, read the
// caption from the cached window after checking its owner on every sample.
// No process handles, global title scan, hooks or changes to Spotify.
namespace {
struct SpotifyDesktop {
    HWND window{};
    DWORD pid{};
    ULONGLONG retryAt{};
    SeekReader seek;

    static bool owned(HWND hwnd,DWORD expected){
        DWORD owner{};
        return hwnd && expected && GetWindowThreadProcessId(hwnd,&owner) && expected==owner;
    }
    static std::vector<DWORD> spotifyIds(){
        com_ptr<IWbemLocator> locator;
        if(FAILED(CoCreateInstance(__uuidof(WbemLocator),nullptr,CLSCTX_INPROC_SERVER,
                 __uuidof(IWbemLocator),locator.put_void())))return {};
        using String=std::unique_ptr<OLECHAR,decltype(&SysFreeString)>;
        String ns(SysAllocString(L"ROOT\\CIMV2"),SysFreeString);
        String lang(SysAllocString(L"WQL"),SysFreeString);
        String query(SysAllocString(L"SELECT ProcessId FROM Win32_Process WHERE Name='Spotify.exe'"),SysFreeString);
        if(!ns || !lang || !query)return {};
        com_ptr<IWbemServices> services;
        if(FAILED(locator->ConnectServer(ns.get(),nullptr,nullptr,nullptr,
                      WBEM_FLAG_CONNECT_USE_MAX_WAIT,nullptr,nullptr,services.put())))return {};
        if(FAILED(CoSetProxyBlanket(services.get(),RPC_C_AUTHN_WINNT,RPC_C_AUTHZ_NONE,nullptr,
                    RPC_C_AUTHN_LEVEL_CALL,RPC_C_IMP_LEVEL_IMPERSONATE,nullptr,EOAC_NONE)))return {};
        com_ptr<IEnumWbemClassObject> rows;
        if(FAILED(services->ExecQuery(lang.get(),query.get(),
            WBEM_FLAG_FORWARD_ONLY|WBEM_FLAG_RETURN_IMMEDIATELY,nullptr,rows.put())))return {};
        std::vector<DWORD> ids;
        const auto limit=GetTickCount64()+500;
        for(int n=0;n<128 && GetTickCount64()<limit;++n){
            com_ptr<IWbemClassObject> row;
            ULONG got=0;
            if(FAILED(rows->Next(250,1,row.put(),&got)) || !got)break;
            VARIANT value{};
            if(SUCCEEDED(row->Get(L"ProcessId",0,&value,nullptr,nullptr)) &&
               (value.vt==VT_I4 || value.vt==VT_UI4) && value.ulVal)
                ids.push_back(value.ulVal);
            VariantClear(&value);
        }
        return ids;
    }
    static bool caption(HWND hwnd,Track &out){
        wchar_t title[2048]{};
        return GetWindowTextW(hwnd,title,int(std::size(title)))>0 && parse_caption(title,out);
    }
    bool read(Track &out){
        if(owned(window,pid)){
            if(caption(window,out))return true;
            // Spotify shows its brand instead of a track while paused.
            if(GetTickCount64()<retryAt)return false;
        }else if(window){
            window=nullptr;pid=0;retryAt=0;seek={};
        }
        if(GetTickCount64()<retryAt)return false;
        retryAt=GetTickCount64()+6000;
        auto ids=spotifyIds();
        if(ids.empty())return false;
        for(auto cls:{L"Chrome_WidgetWin_1",L"SpotifyMainWindow",L"Chrome_WidgetWin_0"}){
            HWND hwnd=nullptr;
            for(int n=0;n<512 && (hwnd=FindWindowExW(nullptr,hwnd,cls,nullptr));++n){
                DWORD owner{};
                if(!GetWindowThreadProcessId(hwnd,&owner) ||
                   std::find(ids.begin(),ids.end(),owner)==ids.end() || GetWindow(hwnd,GW_OWNER))continue;
                if(!caption(hwnd,out))continue;
                window=hwnd;pid=owner;
                return true;
            }
        }
        return false;
    }
    void supplement(Track &track){
        if(!track.title.empty() && track.duration>0)return;
        Track fallback;
        if(!read(fallback))return;
        if(track.title.empty())track=std::move(fallback);
        else if(track.title!=fallback.title || (!track.artist.empty() && track.artist!=fallback.artist))return;
        if(owned(window,pid))seek.sample(window,track);
    }
};
}
