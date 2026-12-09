pub(crate) mod chars;
mod detect;
pub(crate) mod grouping;
mod lang_mapping;
mod script;

pub use self::detect::detect_script;
pub use self::detect::RawScriptInfo;
#[allow(unused_imports)]
pub use self::detect::raw_detect_script;
pub(crate) use self::detect::scan_scripts;
pub use self::script::Script;
