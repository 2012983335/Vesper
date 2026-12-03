#include "rainmetersession.h"
#include <windows.h>
#include <objbase.h>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <vector>
#pragma comment(lib,"version.lib")
namespace rainmeter {
namespace {
namespace fs = std::filesystem;
std::wstring NativePath(const fs::path &path) {
    const auto absolute=fs::absolute(path).lexically_normal().wstring();
    if (absolute.rfind(L"\\\\?\\",0)==0) return absolute;
    if (absolute.rfind(L"\\\\",0)==0) return L"\\\\?\\UNC\\"+absolute.substr(2);
    return L"\\\\?\\"+absolute;
}
WORD NativeMachine(const fs::path &file) {
    std::ifstream input(file,std::ios::binary);
    IMAGE_DOS_HEADER dos{};DWORD signature=0;IMAGE_FILE_HEADER header{};
    input.read(reinterpret_cast<char*>(&dos),sizeof(dos));
    if (!input || dos.e_magic!=IMAGE_DOS_SIGNATURE || dos.e_lfanew<sizeof(dos) || dos.e_lfanew>1024*1024)
        throw std::runtime_error("Invalid plugin PE header");
    input.seekg(dos.e_lfanew);input.read(reinterpret_cast<char*>(&signature),sizeof(signature));
    input.read(reinterpret_cast<char*>(&header),sizeof(header));
    if (!input || signature!=IMAGE_NT_SIGNATURE) throw std::runtime_error("Invalid plugin PE header");
    const auto optional=input.tellg();WORD magic=0;input.read(reinterpret_cast<char*>(&magic),sizeof(magic));
    const size_t directory=magic==IMAGE_NT_OPTIONAL_HDR32_MAGIC ? offsetof(IMAGE_OPTIONAL_HEADER32,DataDirectory) :
        magic==IMAGE_NT_OPTIONAL_HDR64_MAGIC ? offsetof(IMAGE_OPTIONAL_HEADER64,DataDirectory) : 0;
    if (!directory || header.SizeOfOptionalHeader<directory+sizeof(IMAGE_DATA_DIRECTORY)*(IMAGE_DIRECTORY_ENTRY_COM_DESCRIPTOR+1))
        throw std::runtime_error("Invalid plugin optional header");
    IMAGE_DATA_DIRECTORY clr{};
    input.seekg(optional+std::streamoff(directory+sizeof(clr)*IMAGE_DIRECTORY_ENTRY_COM_DESCRIPTOR));
    input.read(reinterpret_cast<char*>(&clr),sizeof(clr));
    if (!input) throw std::runtime_error("Truncated plugin PE header");
    // Managed AnyCPU assemblies report I386 too; the CLR checks their execution flags at load time.
    return clr.VirtualAddress ? 0 : header.Machine;
}
uint64_t Version(const fs::path &file) {
    DWORD ignored=0;
    const DWORD size=GetFileVersionInfoSizeW(file.c_str(),&ignored);
    if (!size || size>1024*1024) return 0;
    std::vector<unsigned char> bytes(size);
    VS_FIXEDFILEINFO *version=nullptr;UINT length=0;
    if (!GetFileVersionInfoW(file.c_str(),0,size,bytes.data()) ||
        !VerQueryValueW(bytes.data(),L"\\",reinterpret_cast<void**>(&version),&length) || length<sizeof(*version)) return 0;
    return (uint64_t(version->dwFileVersionMS)<<32)|version->dwFileVersionLS;
}
DWORD CALLBACK CopyProgress(LARGE_INTEGER,LARGE_INTEGER,LARGE_INTEGER,LARGE_INTEGER,DWORD,DWORD,HANDLE,HANDLE,LPVOID context) {
    const auto &keepGoing=*static_cast<const std::function<bool()>*>(context);
    return keepGoing && !keepGoing()?PROGRESS_CANCEL:PROGRESS_CONTINUE;
}
void CopyTree(const fs::path &from, const fs::path &to, const std::function<bool()> &keepGoing, bool plugins=false) {
    uint64_t bytes = 0;
    size_t files = 0;
    fs::create_directories(NativePath(to));
    for (const auto &entry : fs::recursive_directory_iterator(NativePath(from))) {
        if (keepGoing && !keepGoing()) throw std::runtime_error("Operation cancelled");
        if (GetFileAttributesW(NativePath(entry.path()).c_str()) & FILE_ATTRIBUTE_REPARSE_POINT)
            throw std::runtime_error("Linked resources are not supported");
        const auto target = to / entry.path().lexically_relative(fs::path(NativePath(from)));
        if (entry.is_directory()) fs::create_directories(NativePath(target));
        else if (entry.is_regular_file()) {
            if (plugins && _wcsicmp(entry.path().filename().c_str(),L"VesperCapture.dll")==0)
                throw std::runtime_error("Reserved bridge plugin name");
            if (plugins && _wcsicmp(entry.path().extension().c_str(),L".dll")==0 && fs::exists(target)) {
                const auto bundled=Version(target), supplied=Version(entry.path());
                if (bundled && bundled>=supplied) continue;
            }
            bytes += entry.file_size();
            if (++files > 10000 || bytes > 512ull * 1024 * 1024) throw std::runtime_error("Resource size limit exceeded");
            fs::create_directories(NativePath(target.parent_path()));
            if (!CopyFileExW(NativePath(entry.path()).c_str(),NativePath(target).c_str(),CopyProgress,const_cast<std::function<bool()>*>(&keepGoing),nullptr,0))
                throw std::runtime_error(GetLastError()==ERROR_REQUEST_ABORTED?"Operation cancelled":"Cannot copy skin resources");
        }
    }
}
void WriteUnicode(const fs::path &file, const std::wstring &text) {
    std::ofstream output(file, std::ios::binary);
    const wchar_t bom = 0xfeff;
    output.write(reinterpret_cast<const char *>(&bom), sizeof(bom));
    output.write(reinterpret_cast<const char *>(text.data()), text.size() * sizeof(wchar_t));
    if (!output) throw std::runtime_error("Cannot write runtime settings");
}
}
bool PrepareSkin(const std::wstring &engineDirectory, const std::wstring &skinFile,
                 const std::wstring &packageRoot, const std::wstring &sessionDirectory,
                 PreparedSkin *prepared, std::wstring *error, const std::function<bool()> &keepGoing) {
    try {
        auto root = fs::canonical(packageRoot);
        const auto selected = fs::canonical(skinFile);
        auto relative = selected.lexically_relative(root);
        if (relative.empty() || relative.is_absolute() || *relative.begin() == L".." ||
            _wcsicmp(selected.extension().c_str(), L".ini") != 0) throw std::runtime_error("Invalid skin selection");
        // Older stored ZIP imports included the outer archive wrapper. Use only this RMSKIN's resources/plugins.
        for(auto parent=selected.parent_path();parent!=root&&parent!=parent.parent_path();parent=parent.parent_path())
            if(_wcsicmp(parent.filename().c_str(),L"Skins")==0){root=parent.parent_path();relative=selected.lexically_relative(root);break;}
        const auto session = fs::absolute(sessionDirectory).lexically_normal();
        const auto nested = session.lexically_relative(root);
        if (!nested.empty() && !nested.is_absolute() && *nested.begin() != L"..")
            throw std::runtime_error("Preview session must be outside the source package");
        if (fs::exists(session)) throw std::runtime_error("Preview session already exists");
        bool needsX86=false;
        size_t inspected=0;
        for (const auto &entry : fs::recursive_directory_iterator(NativePath(root))) {
            if (++inspected>10000) throw std::runtime_error("Resource count limit exceeded");
            if (keepGoing && !keepGoing()) throw std::runtime_error("Operation cancelled");
            if (GetFileAttributesW(NativePath(entry.path()).c_str()) & FILE_ATTRIBUTE_REPARSE_POINT)
                throw std::runtime_error("Linked resources are not supported");
            if (!entry.is_regular_file() || _wcsicmp(entry.path().extension().c_str(),L".dll") ||
                _wcsicmp(entry.path().parent_path().filename().c_str(),L"32bit") ||
                _wcsicmp(entry.path().parent_path().parent_path().filename().c_str(),L"Plugins")) continue;
            if (!fs::exists(entry.path().parent_path().parent_path()/L"64bit"/entry.path().filename())) needsX86=true;
        }
        fs::path engine=engineDirectory;
        if (needsX86) {
            engine+=L"-x86";
            if (!fs::exists(engine/L"Rainmeter.exe")) throw std::runtime_error("This suite requires the bundled x86 engine. Reinstall Vesper to restore it.");
        }
        fs::create_directories(session);
        CopyTree(engine, session / L"engine", keepGoing);
        CopyTree(root, session / L"package", keepGoing);
        const auto file = session / L"package" / relative;
        auto skinRoot = file.parent_path();
        bool foundSkinRoot = false;
        for (auto parent = file.parent_path(); parent != session && parent != parent.parent_path(); parent = parent.parent_path()) {
            if (_wcsicmp(parent.filename().c_str(), L"Skins") == 0) { skinRoot = parent; foundSkinRoot = true; break; }
        }
        // A loose self-contained config uses its folder as the root config.
        if (!foundSkinRoot) skinRoot = (session / L"package").parent_path();
        PreparedSkin next;
        next.config = fs::relative(file.parent_path(), skinRoot).wstring();
        next.variant = file.filename().wstring();
        next.source = relative.wstring();
        if (next.config.find_first_of(L"\"\r\n") != std::wstring::npos || next.variant.find_first_of(L"\"\r\n") != std::wstring::npos)
            throw std::runtime_error("Invalid skin command name");
        // Copy the matching plugin directory with its dependency files. Keep newer bundled plugins.
        for (const auto &entry : fs::recursive_directory_iterator(NativePath(session / L"package"))) {
            if (entry.is_directory() && _wcsicmp(entry.path().filename().c_str(),needsX86?L"32bit":L"64bit")==0 &&
                _wcsicmp(entry.path().parent_path().filename().c_str(),L"Plugins")==0) {
                for (const auto &plugin : fs::directory_iterator(entry.path())) {
                    if (!plugin.is_regular_file() || _wcsicmp(plugin.path().extension().c_str(),L".dll")) continue;
                    const auto machine=NativeMachine(plugin.path());
                    if (machine && machine!=(needsX86?IMAGE_FILE_MACHINE_I386:IMAGE_FILE_MACHINE_AMD64)) {
                        if (error) *error=L"Plugin architecture does not match the selected Rainmeter engine: "+plugin.path().filename().wstring();
                        return false;
                    }
                }
                CopyTree(entry.path(),session/L"engine"/L"Plugins",keepGoing,true);
            }
        }
        GUID id{};
        if (FAILED(CoCreateGuid(&id))) throw std::runtime_error("Cannot allocate frame channel");
        wchar_t guid[40]{};StringFromGUID2(id, guid, 40);
        std::wstring prefix(guid + 1, 36);
        std::ifstream input(fs::path(NativePath(file)), std::ios::binary);
        unsigned char bom[2]{};input.read(reinterpret_cast<char *>(bom), 2);input.close();
        const std::wstring section = L"\r\n[VesperCaptureBridge]\r\nMeasure=Plugin\r\nPlugin=VesperCapture\r\nCapturePrefix=" + prefix + L"\r\n";
        std::ofstream append(fs::path(NativePath(file)), std::ios::binary | std::ios::app);
        if (bom[0] == 0xff && bom[1] == 0xfe) append.write(reinterpret_cast<const char *>(section.data()), section.size()*sizeof(wchar_t));
        else {
            std::string ascii;
            ascii.reserve(section.size());
            for (const wchar_t letter : section) ascii.push_back(static_cast<char>(letter));
            append.write(ascii.data(), ascii.size());
        }
        if (!append) throw std::runtime_error("Cannot attach rendering bridge");
        append.close();
        const auto settings = session / L"Rainmeter.ini";
        WriteUnicode(settings, L"[Rainmeter]\r\nVesperFramePrefix=" + prefix + L"\r\nSkinPath=" + skinRoot.wstring() +
            L"\\\r\nTrayIcon=0\r\nLogging=1\r\nDisableVersionCheck=1\r\nDisableAutoUpdate=1\r\n");
        next.engine = (session / L"engine" / L"Rainmeter.exe").wstring();
        next.settings = settings.wstring();
        *prepared = std::move(next);
        return true;
    } catch (const std::exception &failure) {
        if (error) { const std::string text = failure.what(); error->assign(text.begin(), text.end()); }
        return false;
    }
}
}
