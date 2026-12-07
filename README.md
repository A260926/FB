# Local development workbench

Go 1.23+, a C11 compiler, and macOS or Linux with usable /dev/ptmx are required. The only library is the fixed MIT creack/pty copy in vendor; no module download is needed. Build with sh scripts/build.sh, then ./build/workbench and open http://127.0.0.1:8080. The page launches a fixed actor, sends terminal input and shows the broker snapshot. No shell or arbitrary command execution is involved.

The initial production application supports one reader in the broker's process group. The broker is a separate session leader with a controlling terminal; JSON control and status use private pipes, while tty stdin/stdout/stderr remain terminal bytes. Run creates the reader, Input writes the PTY master, and the baseline checks the reader's actual PGID, terminal read and exit code. Multiple jobs and foreground switching are not implemented.

See task_support/jobcontrol-contract.md for the requested extension's public interface and runnable checks. Generated build/, out/ and task-output/ are not initial input.
