// Driver: chọn trình thực thi theo đuôi file.
//
// Không hard-code đường dẫn máy nào. Binary được tìm theo vị trí của chính
// file thực thi này (cây build của CMake), hoặc qua biến môi trường:
//   VEL_VELDANC, VEL_VELDORA, VEL_VELZARD, VEL_VELGRYND
#include <iostream>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <cstdlib>

#ifdef _WIN32
#include <windows.h>
#include <io.h>
#define VEL_EXE_SUFFIX ".exe"
#define VEL_EXECUTABLE(p) (_access((p).c_str(), 0) == 0)
#else
#include <unistd.h>
#include <climits>
#define VEL_EXE_SUFFIX ""
#define VEL_EXECUTABLE(p) (access((p).c_str(), X_OK) == 0)
#endif

using namespace std;

static string executable_dir(const char* argv0) {
    string self;
#ifdef _WIN32
    char buf[MAX_PATH];
    DWORD n = GetModuleFileNameA(nullptr, buf, MAX_PATH);
    if (n > 0) self.assign(buf, n);
#else
    char buf[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n > 0) self.assign(buf, static_cast<size_t>(n));
#endif
    if (self.empty()) self = argv0 ? argv0 : ".";
    size_t slash = self.find_last_of("/\\");
    return slash == string::npos ? string(".") : self.substr(0, slash);
}

// Tìm binary: env override trước, sau đó các vị trí tương đối với thư mục build.
static string locate(const string& env_name, const vector<string>& relative_candidates,
                     const string& exe_dir) {
    if (const char* env = getenv(env_name.c_str())) {
        if (*env) return env;
    }
    for (const auto& rel : relative_candidates) {
        string cand = exe_dir + "/" + rel + VEL_EXE_SUFFIX;
        if (VEL_EXECUTABLE(cand)) return cand;
    }
    return "";
}

struct Target {
    string mode;
    string env_name;
    vector<string> candidates;  // relative to the build directory
};

// Trả về -1 nếu đuôi file không được hỗ trợ, ngược lại là mã thoát của trình con.
static int route_by_extension(const string& filepath, const string& ext, const string& exe_dir) {
    Target t;
    if (ext == ".veldanava") {
        t = {"Veldanava Compiler", "VEL_VELDANC", {"veldanc"}};
    } else if (ext == ".veldora") {
        t = {"Veldora", "VEL_VELDORA", {"Veldora/Veldora"}};
    } else if (ext == ".velzard") {
        t = {"Velzard Interpreter", "VEL_VELZARD", {"Velzard/velzard_Interpreter"}};
    } else if (ext == ".velgrynd") {
        t = {"Velgrynd JIT", "VEL_VELGRYND", {"Velgrynd/velgrynd_JIT"}};
    } else {
        return -1;
    }

    string bin = locate(t.env_name, t.candidates, exe_dir);
    cout << "[Routing] " << filepath << " (" << ext << ") -> " << t.mode << "\n";
    if (bin.empty()) {
        cerr << "[ERROR] " << t.mode << " binary not found. Build the project with CMake, "
             << "or set " << t.env_name << " to its path.\n";
        return 1;
    }
#ifdef _WIN32
    string cmd = "\"" + bin + "\" \"" + filepath + "\"";
    return system(cmd.c_str());
#else
    execl(bin.c_str(), bin.c_str(), filepath.c_str(), nullptr);
    cerr << "[ERROR] Failed to launch " << t.mode << " at " << bin << "\n";
    return 1;
#endif
}

static void print_usage() {
    cout << "running_true_dragon_core - Veldanava ecosystem compiler driver\n";
    cout << "Usage: running_true_dragon_core <file>\n\n";
    cout << "Extensions:\n";
    cout << "  .veldanava  -> veldanc (Veldanava Compiler)\n";
    cout << "  .veldora    -> Veldora (đang đóng băng)\n";
    cout << "  .velzard    -> Velzard Interpreter\n";
    cout << "  .velgrynd   -> Velgrynd JIT\n";
}

int main(int argc, char** argv) {
    if (argc < 2) {
        print_usage();
        return 1;
    }

    string filepath = argv[1];
    size_t dot = filepath.find_last_of('.');
    if (dot == string::npos) {
        cerr << "Error: Unknown file type (no extension)\n";
        return 1;
    }

    string ext = filepath.substr(dot);
    string exe_dir = executable_dir(argv[0]);

    int rc = route_by_extension(filepath, ext, exe_dir);
    if (rc < 0) {
        cerr << "Error: Unsupported extension '" << ext << "'\n";
        cerr << "Supported: .veldanava .veldora .velzard .velgrynd\n";
        return 1;
    }
    return rc;
}
