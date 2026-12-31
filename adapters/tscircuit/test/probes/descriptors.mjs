// Report the open files and sockets, and the state of the descriptors that the
// arguments name. Node.js itself has only other kinds, such as event queues.
import { fstatSync, readFileSync, writeSync } from 'node:fs';

const kinds = ['isFile', 'isDirectory', 'isSocket'];

function examine(fd) {
  let state;
  try {
    state = fstatSync(fd);
  } catch (error) {
    if (error.code !== 'EBADF') throw error;
    return 'closed';
  }
  const kind = kinds.find(name => state[name]());
  if (kind === 'isFile') return `file with ${readFileSync(fd, 'utf8')}`;
  if (kind === 'isSocket') writeSync(fd, 'leaked');
  return kind ?? 'internal';
}

const found = {};
for (let fd = 4; fd < 4096; fd += 1) {
  const state = examine(fd);
  if (!['closed', 'internal'].includes(state)) found[fd] = state;
}
const closed = process.argv.slice(2)
  .filter(fd => examine(Number(fd)) === 'closed');
writeSync(3, JSON.stringify({ found, closed }));
