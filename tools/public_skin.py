"""Use the same native mascot atlas for the common scenes as for gameplay."""
import argparse
from pathlib import Path
import subprocess
from native_mascot import blocks,check,digest,replace,TARGET
from mascot_scenes import COMMON

PUBLIC_HD='8dcfa1b899ea48101b39ecc8dcf012273cab52aef202fd6ab9ebecdb91f932a5'
PUBLIC_LIVE='b726c4b7e1917888bd781d0d24e7fdd8316430c9525e1e40a0e9d178f96d86d9'
PLAY_LIVE='216bdd14c0542af9dcb4f61bee5feed93927cb8c5597680cdacfd61f380b6d67'


def texture_span(data):
    records=list(blocks(data))
    idx=next(i for i,(_,tag,_,_,s) in enumerate(records) if tag==b'TEX ' and b'CHU_UI_CSK_' in s)
    check(records[idx+1][1]==b'CROP' and records[idx+1][3]==8,'Expected 8 fallback poses')
    return records[idx][0],records[idx+2][0]


def apply(root,backup,enabled):
    path=root/COMMON
    current=path.read_bytes()
    check(digest(current) in (PUBLIC_HD,PUBLIC_LIVE),'Unknown public layout')
    if digest(current)==(PUBLIC_LIVE if enabled else PUBLIC_HD):return
    old=(backup/'Native-act05-v3-hd'/COMMON.name).read_bytes()
    check(digest(old)==PUBLIC_HD,'Unknown backup')
    result=old
    if enabled:
        song=(root/TARGET).read_bytes()
        check(digest(song)==PLAY_LIVE,'Requires original V4 gameplay layout')
        a,b=texture_span(old);c,d=texture_span(song)
        result=old[:a]+song[c:d]+old[b:]
        check(digest(result)==PUBLIC_LIVE,'Texture transfer failed')
    check(b'chusanapp.exe' not in subprocess.check_output(['tasklist','/FI','IMAGENAME eq chusanApp.exe','/NH']).lower(),'Exit the game first')
    replace(path,current,result)
    check(path.read_bytes()==result,'Readback failed')


if __name__=='__main__':
    parser=argparse.ArgumentParser();parser.add_argument('action',choices=['enable','restore']);args=parser.parse_args()
    backup=Path(__file__).resolve().parents[1]
    apply(backup.parent/'SDHD - MATE/data/surfboard',backup,args.action=='enable')
