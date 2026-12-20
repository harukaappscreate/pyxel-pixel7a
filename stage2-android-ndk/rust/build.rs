fn main() {
    println!("cargo:rerun-if-changed=c/port_android.c");

    let mut build = cc::Build::new();
    build
        .file("c/port_android.c")
        .opt_level(2)
        .warnings(true);
    build.link_lib_modifier("+whole-archive");
    build.compile("port_android");

    println!("cargo:rustc-link-lib=EGL");
    println!("cargo:rustc-link-lib=GLESv3");
    println!("cargo:rustc-link-lib=aaudio");
    println!("cargo:rustc-link-lib=android");
    println!("cargo:rustc-link-lib=log");
}
