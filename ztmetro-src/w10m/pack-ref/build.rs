fn main() {
    println!("cargo:rerun-if-changed=zlib");
    let mut c = cc::Build::new();
    // Names of their own, so that they do not get mixed up with another zlib in the program.
    c.include("zlib").define("Z_PREFIX", None).define("HAVE_UNISTD_H", None).warnings(false);
    for f in ["deflate", "trees", "support", "appx"] {
        c.file(format!("zlib/{f}.c"));
    }
    c.compile("appxdeflate");
}
