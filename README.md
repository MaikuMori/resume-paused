# resume-paused

Resume apps macOS paused because memory ran out.

When memory and swap run low, macOS can suspend apps. They show as "not
responding" and stay frozen even after memory is freed. This lists them and
resumes them without a restart, so unsaved work is kept.

## Install

    make install

Installs to `~/.local/bin`. Set `PREFIX` to change that.

## Usage

    resume-paused          # list paused apps, confirm, then resume them
    resume-paused --list   # only list them

Close something large first, or macOS may pause the apps again. Resuming needs
root, so it asks for your password through `sudo`.

## How it works

Paused processes carry the `PROC_FLAG_PA_SUSP` flag. The pause is lifted with
`proc_clear_vmpressure`, which `libproc` exports but does not declare in its
public headers.

## License

[MIT](LICENSE)
