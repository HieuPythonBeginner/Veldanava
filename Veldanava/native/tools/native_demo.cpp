// Demo: sinh file ELF x86-64 trực tiếp, rồi chạy thử để kiểm chứng.
// Chương trình sinh ra: in "Hello, native Veldanava!\n" rồi thoát với mã 42.
// Không dùng libc, không dùng assembler/linker ngoài.
//
// Cách dùng: vel_native_demo <đường_dẫn_file_xuất>

#include <cstdio>
#include <string>
#include <sys/wait.h>

#include "vel/native/x64_elf.h"

using namespace vel::native;

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s <output>\n", argv[0]);
        return 2;
    }
    const std::string msg = "Hello, native Veldanava!\n";

    X64Emitter e;
    // write(1, msg, len)
    e.mov_imm(Reg::RAX, 1);
    e.mov_imm(Reg::RDI, 1);
    std::size_t msg_disp = e.lea_rip(Reg::RSI);
    e.mov_imm(Reg::RDX, static_cast<std::uint32_t>(msg.size()));
    e.syscall();
    // exit(42)
    e.mov_imm(Reg::RAX, 60);
    e.mov_imm(Reg::RDI, 42);
    e.syscall();
    // dữ liệu chuỗi nằm ngay sau code
    std::size_t msg_off = e.code.size();
    e.append(std::vector<std::uint8_t>(msg.begin(), msg.end()));
    e.patch_rel32(msg_disp, msg_off);

    write_executable(argv[1], build_elf_x64(e.code));

    // Chạy thử và kiểm tra đầu ra + mã thoát.
    std::string cmd = std::string(argv[1]) + " 2>&1";
    FILE* p = popen(cmd.c_str(), "r");
    if (!p) {
        std::fprintf(stderr, "popen failed\n");
        return 1;
    }
    std::string out;
    char buf[256];
    while (std::fgets(buf, sizeof buf, p)) out += buf;
    int status = pclose(p);
    bool ok_out = out == msg;
    bool ok_exit = WIFEXITED(status) && WEXITSTATUS(status) == 42;
    std::printf("output: %s", out.c_str());
    std::printf("exit code: %d (expected 42)\n", WIFEXITED(status) ? WEXITSTATUS(status) : -1);
    std::printf("%s\n", ok_out && ok_exit ? "[OK] native binary ran correctly" : "[FAIL]");
    return ok_out && ok_exit ? 0 : 1;
}
