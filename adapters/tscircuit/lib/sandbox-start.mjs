// Runs before the program, as the first code after the last privilege drop.
// "ready" on file descriptor 4 tells lib/sandbox.mjs that each step passed.
import { closeSync, writeSync } from 'node:fs';

writeSync(4, 'ready\n');
closeSync(4);
