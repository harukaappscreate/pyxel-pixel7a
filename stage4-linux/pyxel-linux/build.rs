fn main() {
    println!("cargo:rerun-if-changed=c/port_linux.c");
    cc::Build::new()
        .file("c/port_linux.c")
        .opt_level(2)
        .warnings(true)
        .compile("port_linux");
}
