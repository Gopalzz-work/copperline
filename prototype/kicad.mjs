// A CLI release and a KiCad file-format date are separate compatibility decisions.
import { execFileSync } from 'node:child_process';
import { readFileSync, realpathSync } from 'node:fs';
import { dirname, isAbsolute, join, resolve } from 'node:path';

export const profile = Object.freeze({
  versions: Object.freeze(['10.0.8']),
  schematic: 20260306,
  symbol: 20241209,
  libraryTable: 7,
});

export function classify(version, probe=false) {
  if (!/^\d+\.\d+\.\d+$/.test(version)) throw new Error(`Unrecognized KiCad version: ${version}`);
  if (profile.versions.includes(version)) return 'supported';
  if (probe) return 'candidate';
  throw new Error(`KiCad ${version} is not validated. Select ${profile.versions.join(' or ')} with KICAD_CLI or run the disposable --probe trial.`);
}

function discover() {
  const series = profile.versions[0].split('.').slice(0,2).join('.');
  if (process.platform==='win32' && process.env.ProgramFiles) {
    const bin = join(process.env.ProgramFiles,'KiCad',series,'bin');
    const standard = Bun.which('kicad-cli',{PATH:bin});
    if (standard) return standard;
  }
  const found = Bun.which('kicad-cli');
  if (!found) throw new Error('KiCad not found. Set KICAD_CLI to a trusted absolute executable path.');
  return realpathSync(found);
}

export function locate({cli,share}={}) {
  const selected = cli ?? discover();
  if (!isAbsolute(selected)) throw new Error('KICAD_CLI must be an absolute executable path.');
  if (share !== undefined && !isAbsolute(share)) throw new Error('KICAD_SHARE must be an absolute directory.');
  return {cli:resolve(selected),share:share ?? resolve(dirname(selected),'..','share','kicad')};
}

export function requireLibraries(share) {
  const samples = ['symbols/Device.kicad_sym','footprints/Resistor_SMD.pretty/R_0603_1608Metric.kicad_mod'];
  for (const file of samples) {
    const path = join(share,file);
    try {
      if (readFileSync(path).length>0) continue;
    } catch {
      // The same remediation applies to inaccessible, missing and empty files.
    }
    throw new Error(`Cannot read ${path}. Set KICAD_SHARE to the matching KiCad data directory.`);
  }
}

export function kicad({cli=process.env.KICAD_CLI,share=process.env.KICAD_SHARE,probe=false}={}) {
  const paths = locate({cli,share});
  // Follow explicit executable symlinks before deriving the library directory.
  paths.cli = realpathSync(paths.cli);
  if (share === undefined) paths.share = locate({cli:paths.cli}).share;
  function run(...args) {
    return execFileSync(paths.cli,args,{encoding:'utf8',timeout:60000,windowsHide:true});
  }
  const version = run('version').trim();
  const status = classify(version,probe);
  requireLibraries(paths.share);
  return {
    info: {...paths,version,status},
    netlist: (input,out) => run('sch','export','netlist','--format','kicadxml','-o',out,input),
    erc: (input,out,strict=false) => run('sch','erc','--format','json',...(strict?['--exit-code-violations']:[]),'-o',out,input),
    pdf: (input,out,options=[]) => run('sch','export','pdf',...options,'-o',out,input),
    resaveCopy: input => run('sch','upgrade','--force',input),
  };
}

if (import.meta.main) {
  try {
    const {info} = kicad({probe:true});
    process.stdout.write(`${JSON.stringify(info,null,2)}\n`);
    if (info.status!=='supported') {
      process.stderr.write('Unverified release. Run bun --no-install prototype/dual-trial.mjs --probe on the disposable fixture.\n');
      process.exitCode=7;
    }
  } catch (error) {
    process.stderr.write(`KiCad environment: ${error.message}\n`);
    process.exitCode=7;
  }
}
