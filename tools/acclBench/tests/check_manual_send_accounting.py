# SPDX-License-Identifier: MPL-2.0
"""Offline regression of the production send loop and real bounded queue.

Run from the source root with Python 3 and a C++17 compiler on PATH.
No device, SDK binary or service is used.
"""
import shutil
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
SOURCE = ROOT / "tools/acclBench/acclBench.cpp"
text = SOURCE.read_text(encoding="utf-8")
body = text[text.index("void send_data(int stream_label)"):text.index("void receive_data(", text.index("void send_data(int stream_label)"))]

prefix = r"""
#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>
#include <vector>
#include <memx/accl/utils/blocky_queue.h>
using MX::Utils::BQExtFlagX;
using MX::Utils::LockedVar;
std::atomic<bool> runflag{true};
int frame_count=1, max_fps=0;
std::vector<int> sent_frame_count_vector{0};
std::vector<std::chrono::steady_clock::time_point> last_send_time_vector(1);
std::vector<std::vector<float*>> ifmap_vector(1);
struct ModelInfo {int model_index=0;};
std::vector<ModelInfo> model_info_vector(1);
struct RecordingSubmission {
    LockedVar<bool> stopped{false};
    BQExtFlagX<int> queue{1,&stopped};
    bool drain_after_reject=false, stop_after_reject=false;
    int attempts=0, accepted=0, rejected=0;
    bool send_input(const std::vector<float*>&,int,int,int timeout) {
        ++attempts;
        // Mirror the exact public model_manual_send admission semantics.
        // It returns false on push_timeout failure before accepting a job.
        if (!queue.push_timeout(1,timeout)) {
            ++rejected;
            if (drain_after_reject) queue.pop();
            if (stop_after_reject) runflag.store(false);
            return false;
        }
        ++accepted;
        return true;
    }
};
RecordingSubmission* accl_mt=nullptr;
"""
suffix = r"""
int main() {
    bool ok=true;
    for (int test=0; test!=3; ++test) {
        RecordingSubmission recorder;
        accl_mt=&recorder;
        sent_frame_count_vector[0]=0;
        runflag.store(true);
        // First: regular admission. Second: real full queue rejection then
        // an available slot. Third: rejected admission and cancellation.
        if (test) {
            if (!recorder.queue.push_timeout(42,0)) return 2;
            recorder.drain_after_reject=test==1;
            recorder.stop_after_reject=test==2;
        }
        send_data(0);
        const int expected_accepted=test==2 ? 0 : 1;
        const int expected_attempts=test==1 ? 2 : 1;
        bool pass=recorder.accepted==expected_accepted
            && recorder.rejected==(test?1:0)
            && recorder.attempts==expected_attempts
            && sent_frame_count_vector[0]==recorder.accepted;
        std::cout << "case " << test << " attempts=" << recorder.attempts
                  << " accepted=" << recorder.accepted << " counted="
                  << sent_frame_count_vector[0] << " pass=" << pass << std::endl;
        ok &= pass;
    }
    return ok ? 0 : 1;
}
"""
with tempfile.TemporaryDirectory() as work:
    work = Path(work)
    (work / "test.cpp").write_text(prefix + body + suffix, encoding="utf-8")
    inc = ROOT / "mx_accl/include"
    compiler = shutil.which("cl.exe")
    command = ([compiler, "/nologo", "/EHsc", "/std:c++17",
                f"/I{inc}", "test.cpp", "/Fe:test.exe"] if compiler
               else ["c++", "-std=c++17", "-pthread", f"-I{inc}",
                     "test.cpp", "-o", "test.exe"])
    subprocess.run(command, cwd=work, check=True, timeout=60)
    subprocess.run([str(work / "test.exe")], cwd=work, check=True, timeout=5)
