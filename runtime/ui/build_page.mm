// BUILD page (start screen): the parameters the game-code build will use, and what it was built from. The build
// itself stays in runtime/gamebuild.c and is started from Game Files > Rebuild game code; this page only edits and
// shows its inputs (docs/build-gui.md phases 0-2).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <thread>

#include "imgui.h"
#include "option_rows.h"
#include "palette.h"

extern "C" {
#include "../gamelib.h"
#include "../gamelib_isa.h"
#include "../gamebuild.h"
#include "../paths.h"
}

const char *launcher_game_root(void);  // launcher.mm
int launcher_busy(void);
float launcher_build_fraction(void);
int launcher_build_failed(void);
void launcher_job_text(char *out, size_t cap);

static int g_jobs;  // 0: not loaded yet
static bool g_loaded;

static void params_load(void) {
    if (g_loaded) return;
    g_loaded = true;
    std::string p = std::string(rt_data_root()) + "/build-params.txt";
    if (FILE *f = fopen(p.c_str(), "rb")) {
        char line[256];
        while (fgets(line, sizeof line, f)) {
            int n;
            if (sscanf(line, "jobs = %d", &n) == 1 && n > 0) g_jobs = n;
        }
        fclose(f);
    }
}

static void params_save(void) {
    std::string p = std::string(rt_data_root()) + "/build-params.txt";
    if (FILE *f = fopen(p.c_str(), "wb")) {
        fprintf(f, "# Game code build parameters. jobs: compilers at once.\njobs = %d\n", g_jobs);
        fclose(f);
    }
}

// The number of compilers the launcher's build will use (build_game_code in launcher.mm).
int build_jobs(void) {
    params_load();
    int maxt = (int)std::thread::hardware_concurrency();
    if (maxt < 1) maxt = 1;
    return g_jobs >= 1 && g_jobs <= maxt ? g_jobs : maxt;
}

extern "C" void build_page(float scale) {
    params_load();
    int maxt = (int)std::thread::hardware_concurrency();
    if (maxt < 1) maxt = 1;
    opt_begin("##build", scale);
    opt_section("Build");
    int jobs = build_jobs();
    if (opt_int("Compiler jobs", &jobs, 1, maxt, 1, maxt, "%d",
                "Compiler processes at once. More is faster, up to what this machine's memory allows; a compile "
                "that runs out of memory is retried with fewer at a time.")) {
        g_jobs = jobs;
        params_save();
    }
    char id[GAMELIB_FULL_ID_SIZE] = "";
    const char *root = launcher_game_root();
    bool have_id = root && *root && gamelib_wanted_id(root, id, sizeof id);
    opt_disable_next();
    opt_action("Library id", have_id ? id : "Game files not set up", "The key the build cache and the game library use. "
               "Changing the compiler flags changes it, so every piece is rebuilt.", false);
    opt_disable_next();
    opt_action("Modules", "main, sdk", "The code modules this build generates and compiles.", false);
    opt_disable_next();
    opt_action("Library flags", "-O2 (fixed)", "The flags the generated code is compiled with; changing them would "
               "change the library id and force a full rebuild.");
    opt_section("Parameters file");
    if (opt_action("Save parameters", "build-params.txt", "Writes the values above next to the game data.", true))
        params_save();
    if (opt_action("Reset compiler jobs", "", "Back to one compiler per hardware thread.", true)) {
        g_jobs = maxt;
        params_save();
    }
    if (gamebuild_available()) {
        ImGui::Dummy(ImVec2(0, 6 * scale));
        ImGui::PushTextWrapPos(0);
        ImGui::TextDisabled("Start the build from Game Files > More > Rebuild game code.");
        ImGui::PopTextWrapPos();
    } else {
        ImGui::Dummy(ImVec2(0, 6 * scale));
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(PAL_WARN_V4,
                           "This copy has no build tools (generator and compiler), so game code can't be built here.");
        ImGui::PopTextWrapPos();
    }
    char job[256] = "";
    launcher_job_text(job, sizeof job);
    char state[32];
    if (launcher_busy()) snprintf(state, sizeof state, "%.0f%%", launcher_build_fraction() * 100);
    else snprintf(state, sizeof state, "%s", launcher_build_failed() ? "Failed" : "Idle");
    opt_section("Run");
    opt_disable_next();
    opt_action("Current build", state, job[0] ? job : "No build running right now.");
    opt_end();
}
