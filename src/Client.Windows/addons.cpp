#include "launcher.h"

namespace dr {
namespace {
const uint64_t maximum_file=33554432;
const char* install_journal=".dr-client/android-addon-install.json";
const char* removal_journal=".dr-client/addon-removal.json";
const char* selection_path="Addons/Runtime/selection.json";
using Files=std::map<std::string,Bytes>;
using Guard=std::function<void()>;
using Checkpoint=std::function<void(const std::string&)>;
std::string lower(std::string value) {std::transform(value.begin(),value.end(),value.begin(),[](unsigned char c){return static_cast<char>(tolower(c));});return value;}
bool ends(const std::string& value,const std::string& suffix) {return value.size()>=suffix.size()&&value.compare(value.size()-suffix.size(),suffix.size(),suffix)==0;}
const Json& definition(const std::string& id) {
    for(const auto& item:addon_catalog())if(item.at("id")==id)return item;
    throw std::runtime_error("Unknown addon.");
}
std::vector<std::string> definition_paths(const Json& item) {
    std::vector<std::string> result={"Addons/"+item.at("directory").get<std::string>()+"/addon.ini"};
    for(const auto& directory:item.at("legacyDirectories"))result.push_back("Addons/"+directory.get<std::string>()+"/addon.ini");
    return result;
}
bool definition_path(const std::string& path) {
    for(const auto& item:addon_catalog())for(const auto& p:definition_paths(item))if(p==path)return true;
    return false;
}
std::string saved_path(const std::string& path) {require(definition_path(path),"Unknown addon definition.");return path.substr(0,path.size()-9)+"addon.saved.ini";}
bool saved_definition_path(const std::string& path) {for(const auto& item:addon_catalog())for(const auto& p:definition_paths(item))if(saved_path(p)==path)return true;return false;}
std::set<std::string> selection_ids(const Json& saved) {
    std::set<std::string> ids,paths,expected,previous,original;
    require(saved.at("schema")==1&&saved.at("addons").is_array()&&saved.at("addons").size()<=addon_catalog().size()+1&&saved.at("definitions").is_array()&&saved.at("definitions").size()<=64,"Invalid addon selection.");
    for(const auto& id:saved.at("addons")){std::string value=id;require(original.insert(value).second,"Duplicate addon selection.");const auto mapped=value=="sort-bank-pages"?std::string("loadouts"):value;ids.insert(mapped);for(const auto& path:definition_paths(definition(mapped)))expected.insert(path);if(value=="sort-bank-pages")previous.insert("Addons/SortBankPages/addon.ini");else if(value=="loadouts")previous.insert("Addons/Loadouts/addon.ini");else for(const auto& path:definition_paths(definition(value)))previous.insert(path);}
    for(const auto& path:saved.at("definitions"))require(paths.insert(path.get<std::string>()).second,"Duplicate addon selection definition.");
    require(paths==expected||paths==previous,"Invalid addon selection definitions.");return ids;
}
std::set<std::string> selection(const Path& root) {
    std::set<std::string> ids;Path path=under(root,selection_path);
    if(exists(path))return selection_ids(parse(read(path,8192)));
    for(const auto& item:addon_catalog())if(addon_installed(root,item.at("id")))ids.insert(item.at("id"));
    return ids;
}
Bytes selection_bytes(const std::set<std::string>& ids) {
    std::set<std::string> paths;for(const auto& id:ids)for(const auto& path:definition_paths(definition(id)))paths.insert(path);
    return json_bytes(Json({{"schema",1},{"addons",Json::Array(ids.begin(),ids.end())},
        {"definitions",Json::Array(paths.begin(),paths.end())}}));
}
Files select_files(const Path& root,Files files,const std::string& id,bool all) {
    const bool has_selection=exists(under(root,selection_path));
    if(all){
        if(has_selection)files.emplace(selection_path,Bytes{});
        return files;
    }
    if(id.empty()&&!has_selection)return files;
    auto ids=selection(root);
    if(!id.empty()){definition(id);if(!exists(under(root,"Addons/Runtime/Addons.dll")))ids.clear();ids.insert(id);}
    for(auto it=files.begin();it!=files.end();) {
        bool selected=!ends(it->first,"/addon.ini");
        for(const auto& selected_id:ids)for(const auto& path:definition_paths(definition(selected_id)))if(path==it->first)selected=true;
        if(!selected)it=files.erase(it);else ++it;
    }
    files[selection_path]=selection_bytes(ids);return files;
}
bool allowed(const std::string& path) {
    if(path=="d3d9.dll"||path=="d3d9.previous.dll"||path=="Addons/Runtime/Addons.dll"||path=="Addons/Runtime/ui.bin"||path=="Addons/Runtime/ui-resources.json"||path=="Addons/Runtime/Update.ps1"||path=="Addons/Update.cmd"||path=="Addons/Update.sh"||path=="Addons/Update.command"||path=="Addons/Runtime/macOS.py"||path==selection_path||saved_definition_path(path))return true;
    return std::count(path.begin(),path.end(),'/')==2&&((path.find("Addons/Licenses/")==0&&ends(path,".txt"))||(path.find("Addons/")==0&&ends(path,"/addon.ini")));
}
bool preserve(const std::string& path) {return ends(lower(path),".ini")||path.find("Addons/Licenses/")==0;}
bool removable_selection_file(const std::string& path) {return path==selection_path||definition_path(path);}
Bytes addon_read(const Path& path) {auto data=read(path,maximum_file);require(!data.empty(),"Invalid empty addon file.");return data;}
Json current(const Path& root,const std::string& path) {Path file=under(root,path);return exists(file)?Json(hash(read(file,maximum_file))):Json(nullptr);}
std::string identity() {GUID id;require(SUCCEEDED(CoCreateGuid(&id)),"Cannot create addon transaction.");return hex(reinterpret_cast<const unsigned char*>(&id),sizeof id);}
Path backup_path(const Path& root,const std::string& id,bool removal) {return under(root,std::string(removal?".dr-client/addon-backups/":".dr-client/android-addon-backups/")+id);}
std::set<std::string> hashes(const Json& manifest,const char* key) {
    const auto& list=manifest.at(key);require(list.is_array()&&list.size()<=64,"Invalid addon compatibility list.");std::set<std::string> result;
    for(const auto& value:list){std::string digest=value;require(valid_hash(digest)&&result.insert(digest).second,"Invalid addon compatibility checksum.");}return result;
}
Json public_manifest(std::string* tag=nullptr) {
    const auto asset=published_asset("Dungeon-Runners-Addons","package.json",131072);
    auto result=parse(asset.data);
    const auto start=asset.tag.front()=='V'||asset.tag.front()=='v'?1u:0u;
    require(result.at("schema")==1&&result.at("version")==asset.tag.substr(start),"The addon manifest does not match the public release.");
    if(tag) *tag=asset.tag;
    return result;
}
void verify_client(const Path& root,const Json& manifest) {
    auto image=addon_read(under(root,"DungeonRunners.exe"));bool valid=false;
    if(manifest.contains("clientCompatibility"))valid=compatible(image,manifest.at("clientCompatibility"));
    else {auto clients=hashes(manifest,"clients");valid=clients.count(hash(image))!=0;}
    require(valid,"This addon release does not support the installed game executable. Your files were preserved.");
}
Files archive_files(const Bytes& archive,const Json& manifest,const Path& root) {
    require(!archive.empty()&&archive.size()<=maximum_file,"Invalid addon archive size.");mz_zip_archive zip{};
    require(mz_zip_reader_init_mem(&zip,archive.data(),archive.size(),0)!=0,"Invalid addon archive.");Files files;
    try {
        mz_uint count=mz_zip_reader_get_num_files(&zip);require(count>=2&&count<=512,"Invalid addon archive entry count.");
        std::map<std::string,mz_uint> indices;std::set<std::string> seen;uint64_t size=0;
        for(mz_uint i=0;i<count;i++) {
            mz_zip_archive_file_stat info{};require(mz_zip_reader_file_stat(&zip,i,&info)!=0,"Invalid addon archive entry.");std::string path=info.m_filename;
            require(mz_zip_reader_get_filename(&zip,i,nullptr,0)==path.size()+1&&!info.m_is_directory&&!info.m_is_encrypted&&((info.m_external_attr>>16)&0xf000)!=0xa000&&!(info.m_external_attr&0x400)&&info.m_uncomp_size<=maximum_file&&seen.insert(lower(path)).second,"Invalid, linked or duplicate addon archive entry.");
            under(root,path);size+=info.m_uncomp_size;require(size<=67108864,"The addon archive is too large.");indices.emplace(path,i);
        }
        require(indices.count("package.json")&&(manifest.contains("setup")?manifest.at("setup")=="rust-v1":indices.count("Install.ps1")!=0),"The addon package is incomplete.");
        auto extract=[&](const std::string& path){auto it=indices.find(path);require(it!=indices.end(),"An addon file is missing from the archive.");mz_zip_archive_file_stat info{};require(mz_zip_reader_file_stat(&zip,it->second,&info)!=0&&info.m_uncomp_size>0,"Invalid addon file.");Bytes data(static_cast<size_t>(info.m_uncomp_size));require(mz_zip_reader_extract_to_mem(&zip,it->second,data.data(),data.size(),0)!=0,"Addon extraction verification failed.");return data;};
        require(parse(extract("package.json"))==manifest,"Addon package manifest mismatch.");
        const auto& entries=manifest.at("files");require(entries.is_array()&&entries.size()>=2&&entries.size()<=128,"Invalid addon file count.");seen.clear();
        for(const auto& entry:entries) {
            check_cancelled();std::string path=entry.at("path"),digest=entry.at("sha256");
            require(allowed(path)&&path!="d3d9.previous.dll"&&valid_hash(digest)&&seen.insert(lower(path)).second,"Invalid addon file identity.");
            auto data=extract(path);require(hash(data)==digest,"Addon file verification failed.");files.emplace(path,std::move(data));
        }
        for(const auto& entry:indices)if(entry.first.find("Addons/Licenses/")==0) {
            require(allowed(entry.first),"Invalid addon license.");if(!files.count(entry.first))files.emplace(entry.first,extract(entry.first));
        }
        require(files.count("d3d9.dll")&&files.count("Addons/Runtime/Addons.dll")&&files.count("Addons/Runtime/ui-resources.json")&&files.count("Addons/Licenses/LICENSE.txt"),"Addon runtime or license is missing.");
    }catch(...){mz_zip_reader_end(&zip);throw;}
    mz_zip_reader_end(&zip);return files;
}
Files prepare(const Path& root,const Json& manifest,Files files) {
    auto loaders=hashes(manifest,"loaders"),graphics=hashes(manifest,"chainLoaders");require(loaders.count(hash(files.at("d3d9.dll")))!=0,"The package loader is not recognized.");
    Path loader=under(root,"d3d9.dll");
    if(exists(loader)) {
        auto original=addon_read(loader);std::string digest=hash(original);require(loaders.count(digest)||graphics.count(digest),"An unknown d3d9.dll is installed. It was left untouched.");
        if(graphics.count(digest)) {Path previous=under(root,"d3d9.previous.dll");require(!exists(previous)||hash(addon_read(previous))==digest,"A different graphics backup already exists.");files.emplace("d3d9.previous.dll",std::move(original));}
    }
    for(auto& file:files)if(definition_path(file.first)&&!exists(under(root,file.first))&&exists(under(root,saved_path(file.first))))file.second=addon_read(under(root,saved_path(file.first)));
    for(auto it=files.begin();it!=files.end();) {Path target=under(root,it->first);if(exists(target)&&(preserve(it->first)||current(root,it->first)==hash(it->second)))it=files.erase(it);else ++it;}
    const auto marker=files.find(selection_path);
    const bool selected=marker==files.end()?exists(under(root,selection_path)):!marker->second.empty();
    if(selected){auto ids=marker==files.end()?selection(root):selection_ids(parse(marker->second));
        for(const auto& item:addon_catalog())if(!ids.count(item.at("id")))for(const auto& path:definition_paths(item))if(exists(under(root,path))){files[saved_path(path)]=addon_read(under(root,path));files[path]=Bytes{};}
    }
    return files;
}
void recover_one(const Path& root,bool removal) {
    Path path=under(root,removal?removal_journal:install_journal);if(!exists(path))return;
    Json journal=parse(read(path,removal?16384:131072));std::string id=journal.at("id");const auto& entries=journal.at("files");bool committed=journal.at("committed");
    require(id.size()==32&&id.find_first_not_of("0123456789abcdefABCDEF")==std::string::npos&&entries.is_array()&&!entries.empty()&&entries.size()<=(removal?2u:160u),"Invalid addon recovery journal.");
    Path backup=backup_path(root,id,removal);std::set<std::string> seen;Files originals;
    for(const auto& entry:entries) {
        std::string name=entry.at("path");Json before=entry.at(removal?"hash":"before"),after=entry.at(removal?"replacementHash":"after");
        require(allowed(name)&&(!removal||name=="d3d9.dll"||name=="Addons/Runtime/Addons.dll")&&seen.insert(lower(name)).second&&(before.is_null()?!removal:valid_hash(before))&&(after.is_null()?(removal||(removable_selection_file(name)&&!before.is_null())):valid_hash(after))&&(!removal||after.is_null()||name=="d3d9.dll"),"Invalid addon recovery file.");under(root,name);
        if(!committed) {
            if(!before.is_null()) {auto data=read(under(backup,name),maximum_file);require(hash(data)==before,"Addon recovery backup verification failed.");originals.emplace(name,std::move(data));}
            auto now=current(root,name);require(now==before||now==after||(removal&&now.is_null()),"An addon was edited during installation. Files and backups were preserved.");
        }
    }
    if(!committed)for(auto it=entries.rbegin();it!=entries.rend();++it) {
        std::string name=it->at("path");Json before=it->at(removal?"hash":"before"),after=it->at(removal?"replacementHash":"after"),now=current(root,name);
        require(now==before||now==after||(removal&&now.is_null()),"An addon changed during recovery. Backup preserved.");
        if(before.is_null()){if(!now.is_null())require(DeleteFileW(under(root,name).c_str())!=0,"Cannot restore addon installation.");}
        else if(now!=before)atomic_write(under(root,name),originals.at(name));
    }
    folders(backup);Path receipt=under(backup,committed?(removal?"removed.json":"installed.json"):"restored.json");require(!exists(receipt)&&MoveFileW(path.c_str(),receipt.c_str())!=0,"Cannot finish addon recovery.");
}
void apply(const Path& root,const Files& files,bool removal,const Guard& guard,const Progress& progress={},const Checkpoint& checkpoint={}) {
    if(files.empty())return;require(files.size()<=(removal?2u:160u),"Invalid addon transaction.");std::set<std::string> seen;Json entries=Json::array();
    std::string id=identity();Path backup=backup_path(root,id,removal);
    for(const auto& file:files) {
        if(file.first==selection_path&&!file.second.empty()){require(file.second.size()<=8192,"Invalid addon selection size.");selection_ids(parse(file.second));}
        require(allowed(file.first)&&(!removal||file.first=="d3d9.dll"||file.first=="Addons/Runtime/Addons.dll")&&(removal||!file.second.empty()||removable_selection_file(file.first))&&file.second.size()<=maximum_file&&seen.insert(lower(file.first)).second,"Invalid addon transaction file.");
        Json before=current(root,file.first),after=file.second.empty()?Json(nullptr):Json(hash(file.second));require(!removal||!before.is_null(),"The addon selected for removal is missing.");
        require(!after.is_null()||!before.is_null(),"The addon selected for removal is missing.");
        entries.push_back({{"path",file.first},{removal?"hash":"before",before},{removal?"replacementHash":"after",after}});
        if(!before.is_null()){auto original=read(under(root,file.first),maximum_file);require(hash(original)==before,"An addon changed before installation.");atomic_write(under(backup,file.first),original);}
    }
    check_cancelled();guard();for(const auto& entry:entries)require(current(root,entry.at("path"))==entry.at(removal?"hash":"before"),"An addon changed before installation.");
    Json journal={{"id",id},{"committed",false},{"files",entries}};Path path=under(root,removal?removal_journal:install_journal);require(!exists(path),"Recover the interrupted addon operation first.");atomic_write(path,json_bytes(journal));
    try {
        if(checkpoint)checkpoint("journal");uint64_t done=0;
        for(const auto& entry:entries) {
            check_cancelled();guard();std::string name=entry.at("path");require(current(root,name)==entry.at(removal?"hash":"before"),"An addon changed during installation.");
            if(progress)progress(removal?"Uninstalling addons":"Installing addons",done,files.size());
            const auto& data=files.at(name);if(data.empty())require(DeleteFileW(under(root,name).c_str())!=0,"Cannot remove addon runtime.");else atomic_write(under(root,name),data);
            if(checkpoint)checkpoint("write:"+name);done++;
        }
        check_cancelled();if(checkpoint)checkpoint("commit");journal["committed"]=true;atomic_write(path,json_bytes(journal));recover_one(root,removal);
    }catch(...){recover_one(root,removal);throw;}
}
Files removal_files(const Path& root,const Json& manifest) {
    auto loaders=hashes(manifest,"loaders"),graphics=hashes(manifest,"chainLoaders");Files files;auto loader=current(root,"d3d9.dll");
    require(loader.is_null()||loaders.count(loader.get<std::string>())||graphics.count(loader.get<std::string>()),"The installed d3d9.dll is not recognized. No files were removed.");
    if(exists(under(root,"Addons/Runtime/Addons.dll")))files.emplace("Addons/Runtime/Addons.dll",Bytes{});
    if(!loader.is_null()&&!graphics.count(loader.get<std::string>())) {
        Bytes replacement;Path previous=under(root,"d3d9.previous.dll");if(exists(previous)){replacement=addon_read(previous);require(graphics.count(hash(replacement))!=0,"The preserved graphics library is not recognized. No files were removed.");}
        files.emplace("d3d9.dll",std::move(replacement));
    }
    return files;
}
// Keep the game lock, selection and rollback in the launcher. Only run our embedded host tool.
Bytes prepare_addons(const Path& root,const Json& manifest,const Bytes& archive,const Bytes& metadata) {
    if(!FindResourceW(nullptr,MAKEINTRESOURCEW(150),RT_RCDATA) ||
       !GetProcAddress(GetModuleHandleW(L"kernel32.dll"),"GetSystemTimePreciseAsFileTime"))
        return addon_skin(root,metadata);
    const auto stage=under(local_data(),"addon-"+identity());
    folders(directory(stage));
    require(CreateDirectoryW(stage.c_str(),nullptr)!=0,"Cannot create setup workspace.");
    const auto exe=under(stage,"addon-setup.exe"), package=under(stage,"package.json");
    const auto zip=under(stage,"addons.zip"), output=under(stage,"ui.bin");
    auto cleanup=[&]{
        for(const auto& file:{exe,package,zip,output})DeleteFileW(file.c_str());
        RemoveDirectoryW(stage.c_str());
    };
    try {
        write(exe,resource(150));
        write(package,json_bytes(manifest,0));
        write(zip,archive);
        check_cancelled();
        require(start(exe,{L"prepare",root,package,zip,output},stage,true,false,true)==0,"Addon setup rejected the package or game data.");
        auto data=read(output,maximum_file);
        const auto info=parse(metadata);
        require(info.at("sha256")==hash(data)&&info.at("size")==data.size(),"Invalid addon cache.");
        cleanup();
        return data;
    } catch(...) {cleanup();throw;}
}
Files public_files(const Path& root,Json& manifest,const Progress& progress) {
    if(progress)progress("Checking addons",0,0);std::string tag;manifest=public_manifest(&tag);verify_client(root,manifest);
    if(progress)progress("Downloading addons",0,0);auto archive=download("https://github.com/MaxmilianBaron/Dungeon-Runners-Addons/releases/download/"+tag+"/Dungeon-Runners-Addons.zip",maximum_file);auto files=archive_files(archive,manifest,root);
    files.erase("Addons/Update.cmd");
    files.erase("Addons/Runtime/Update.ps1");
    if(progress)progress("Preparing addons",0,0);files["Addons/Runtime/ui.bin"]=prepare_addons(root,manifest,archive,files.at("Addons/Runtime/ui-resources.json"));return files;
}
}
const Json& addon_catalog() {static const Json catalog=parse(resource(106));return catalog;}
std::string addon_update_version(const Path& root) {
    if(!exists(under(root,"Addons/Runtime/Addons.dll")))return {};
    const auto manifest=public_manifest();
    const auto& entries=manifest.at("files");
    require(entries.is_array()&&entries.size()>=2&&entries.size()<=128,"Invalid addon file count.");
    const bool selective=exists(under(root,selection_path));
    std::set<std::string> enabled;
    if(selective)for(const auto& id:selection(root))
        for(const auto& path:definition_paths(definition(id)))enabled.insert(path);
    bool different=false;
    for(const auto& entry:entries) {
        const std::string path=entry.at("path"),digest=entry.at("sha256");
        require(allowed(path)&&valid_hash(digest),"Invalid addon file identity.");
        if(path=="Addons/Update.cmd"||path=="Addons/Runtime/Update.ps1")continue;
        if(selective&&ends(path,"/addon.ini")&&!enabled.count(path))continue;
        const Path file=under(root,path);
        if(!exists(file))different=true;
        else if(!preserve(path)&&(length(file)>maximum_file||file_hash(file)!=digest))different=true;
    }
    cache_addon_loader(root,manifest);
    return different?manifest.at("version").get<std::string>():std::string{};
}
bool addon_installed(const Path& root,const std::string& id) {
    if(!exists(under(root,"Addons/Runtime/Addons.dll")))return false;
    for(const auto& path:definition_paths(definition(id)))if(exists(under(root,path)))return true;
    return false;
}
void recover_addons(const Path& root) {recover_one(root,false);recover_one(root,true);}
void install_addons(const Path& root,const Progress& progress,const std::string& id,bool all) {
    if(!id.empty())definition(id);
    game_closed();installation_lock(root,[&]{recover(root);recover_addons(root);recover_graphics(root);Json manifest;auto files=select_files(root,public_files(root,manifest,progress),id,all);files=prepare(root,manifest,std::move(files));check_cancelled();game_closed();verify_client(root,manifest);cache_addon_loader(root,manifest);apply(root,files,false,game_closed,progress);});
}
void remove_addon(const Path& root,const Progress& progress,const std::string& id) {
    const auto paths=definition_paths(definition(id));
    game_closed();installation_lock(root,[&]{recover(root);recover_addons(root);recover_graphics(root);auto ids=selection(root);ids.erase(id);Files files={{selection_path,selection_bytes(ids)}};
        for(const auto& path:paths)if(exists(under(root,path))){files[saved_path(path)]=addon_read(under(root,path));files[path]=Bytes{};}
        apply(root,files,false,game_closed,progress);
    });
}
void remove_addons(const Path& root,const Progress& progress) {
    game_closed();installation_lock(root,[&]{recover(root);recover_addons(root);recover_graphics(root);if(progress)progress("Checking addons",0,0);auto manifest=public_manifest();apply(root,removal_files(root,manifest),true,game_closed,progress);});
}
void verify_local_addons(const Path& root,const Path& package,const Path& archive,const Path& result) {
    auto manifest=parse(read(package,131072));
    verify_client(root,manifest);
    const auto zip=read(archive,maximum_file);
    const auto files=archive_files(zip,manifest,root);
    const auto& metadata=files.at("Addons/Runtime/ui-resources.json");
    const auto data=prepare_addons(root,manifest,zip,metadata);
    require(data==addon_skin(root,metadata),"Resource generators disagree.");
    write(result,json_bytes(Json({{"version",manifest.at("version")},{"uiSha256",hash(data)}}),2));
}
void verify_addon_package(const Path& root,const Path& result) {
    Json manifest;auto files=public_files(root,manifest,{});Json checked=Json::array();for(const auto& file:files)checked.push_back({{"path",file.first},{"sha256",hash(file.second)},{"size",file.second.size()}});
    write(result,json_bytes(Json({{"version",manifest.at("version")},{"clientVerified",true},{"uiVerified",true},{"files",checked}}),2));
}
}
