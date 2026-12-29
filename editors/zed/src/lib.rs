//! Tells Zed how to start `o5s lsp`.

use zed_extension_api::{self as zed, settings::LspSettings};

struct O5Script;

impl zed::Extension for O5Script {
    fn new() -> Self {
        O5Script
    }

    fn language_server_command(
        &mut self,
        server: &zed::LanguageServerId,
        worktree: &zed::Worktree,
    ) -> zed::Result<zed::Command> {
        let set = LspSettings::for_worktree(server.as_ref(), worktree)?.binary;
        let (path, args, env) = match set {
            Some(set) => (set.path, set.arguments, set.env),
            None => (None, None, None),
        };
        // With a slash in it, `which` looks from the root of the worktree on.
        let command = path
            .or_else(|| worktree.which("o5s"))
            .or_else(|| worktree.which("bin/o5s"))
            .ok_or("cannot find `o5s`: put it on the PATH, or set `lsp.o5s.binary.path`")?;
        let mut all = worktree.shell_env();
        all.extend(env.unwrap_or_default());
        Ok(zed::Command {
            command,
            args: args.unwrap_or_else(|| vec!["lsp".into()]),
            env: all,
        })
    }
}

zed::register_extension!(O5Script);
