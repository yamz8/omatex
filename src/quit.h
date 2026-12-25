#pragma once

// Makes the end of the session (SIGTERM), a closed terminal (SIGHUP) and
// Ctrl+C in one (SIGINT) an ordinary quit, so the last words typed are saved.
void quitOnSignals();
