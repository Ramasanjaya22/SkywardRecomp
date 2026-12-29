//! The start screen's "Configuration" row (runtime/ui/launcher.mm status_check_configuration), cut out of the source and
//! run: a game that is set up is "Ready" at every start, not only in the one where its folder was picked (issue #89).

use skyward_repotests::*;
use std::fs;

#[test]
fn configuration_row_follows_the_setup() {
    if !have_cc() {
        return eprintln!("SKIP no C compiler");
    }
    let src = read("runtime/ui/launcher.mm");
    let at = src.find("static StatusCheckRow status_check_configuration(").expect("status_check_configuration");
    let body = &src[at..at + src[at..].find("\n}\n").expect("its end") + 3];
    let dir = Scratch::new("status-checklist");
    let cpp = dir.path("row.cpp");
    let head = "#include <cstring>\n#include <string>\nenum class StatusCheckLevel { Ok, Warning, Error, Neutral };\n\
                struct StatusCheckRow { StatusCheckLevel level; std::string value; };\nstatic std::string g_root, g_found;\n";
    let check = r#"
static bool is(const char *status, const char *want) { return status_check_configuration(status).value == want; }
int main() {
    if (!is("", "Not set")) return 1;
    g_root = "extracted";
    if (!is("", "Ready")) return 2;  // set up in an earlier session, nothing picked in this one
    if (!is("No game files yet", "Not detected")) return 3;
    g_found = "Using the extracted game files";
    if (!is("No game files yet", "Ready")) return 4;  // picked, not set up yet
    return 0;
}
"#;
    fs::write(&cpp, format!("{head}{body}{check}")).unwrap();
    let cxx = vec!["clang++".to_string()];
    let exe =
        compile_with(&cxx, &dir, "row", &["-std=c++17", &cpp.to_string_lossy()]).unwrap_or_else(|e| panic!("{e}"));
    let r = run(&exe, &[]);
    assert!(r.ok(), "check failed: {}", r.both());
}
