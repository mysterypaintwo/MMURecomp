// Read by the PS5 Homebrew Launcher (websrv): the title and how to start it.
async function main() {
    const folder = window.workingDir;
    return {
        mainText: "Mega Man Unlimited",
        secondaryText: "Native port",
        onclick: async () => ({
            path: folder + "/eboot.elf",
            cwd: folder,
            env: { HOME: folder },
            args: [],
        }),
    };
}
