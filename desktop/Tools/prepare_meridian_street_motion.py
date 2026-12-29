"""Bake the existing Meridian motion-capture performances onto the supplied residents."""

import argparse
from functools import lru_cache
import hashlib
import json
from pathlib import Path

import numpy as np

from prepare_meridian_motion import FPS, SOURCE, Rig, qmatrix, quaternion, read_capture, write_motion

RIGS=SOURCE.parents[1]/'characters/meridian/rigs.json'


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('cache',type=Path)
    parser.add_argument('destination',type=Path)
    parser.add_argument('roles',nargs='*',help='Street rig names to bake; defaults to the entire cast')
    parser.add_argument('--locomotion-only',action='store_true',help='Bake one walk and a neutral standing pose per rig')
    parser.add_argument('--gaits',action='store_true',help='Rebuild the shipped walking and waiting banks only')
    args=parser.parse_args()
    roster=json.loads(RIGS.with_name('meshes.json').read_text())
    sources=json.loads((SOURCE/'takes.json').read_text())['sources']
    archive=json.loads((SOURCE/'performances.json').read_text())
    references=json.loads(RIGS.read_text())
    rigs={name:Rig(references[name]) for name in (args.roles or references)}

    @lru_cache(maxsize=1)
    def capture(key):
        path=args.cache/(key+'.bvh')
        data=path.read_bytes()
        header=f'blob {len(data)}\0'.encode()
        if hashlib.sha1(header+data).hexdigest()!=sources[key]['git_blob']:
            raise ValueError(f'Invalid capture {key}')
        return read_capture(path)

    # The intervals reproduce the curated selection, including standing support
    # for conversations originally recorded with travel across the volume.
    for entry in archive:
        group=entry['action']
        stride=2 if group in ('Walk','Wait') else 4
        index=entry['variant']-1
        if args.locomotion_only and (group not in ('Walk','Wait') or index!=0):
            continue
        if args.gaits and group not in ('Walk','Wait'):
            continue
        if index%stride:
            continue
        take=capture(entry['take'])
        start=round((entry['start_s']-take[-1])*FPS)
        end=round((entry['end_s']-take[-1])*FPS)
        contacts=[(round(sec*FPS),bool(foot)) for foot,sec in enumerate(entry['contacts'])]
        support=entry.get('standing_support')
        if support:
            calm=capture(support['take'])
            standing=round((support['start_s']-calm[-1])*FPS)
        for role,rig in rigs.items():
            if roster[role.removeprefix('Street')].get('locomotion_only') and (index or group not in ('Walk','Wait')):
                continue
            loc,trans,speed=rig.retarget(take,start,end,group=='Walk',contacts,64. if group=='Dance' else 29.,
                                        plant_soles=group!='Dance',fit_body=role if group in ('Walk','Wait') else None)
            if support:
                balance,trans,_=rig.retarget(calm,standing,standing+end-start,False,[],plant_soles=True,
                                                fit_body=role if group=='Wait' else None)
                if group=='Wait':
                    # Changing pelvic support must not tip the neck or shoulders.
                    old_hips=qmatrix(loc['hips'])
                    new_hips=qmatrix(balance['hips'])
                    loc['spine']=quaternion(np.swapaxes(new_hips,-2,-1)@old_hips@qmatrix(loc['spine']))
                for bone,source in rig.mapping.items():
                    if source=='Hips' or any(part in source for part in ('Leg','Foot','Toe')):
                        loc[bone]=balance[bone]
            if not np.isfinite(trans).all() or any(not np.isfinite(curve).all() for curve in loc.values()):
                raise ValueError(f'Invalid keys for {role}/{group}/{index}')
            write_motion(args.destination,role,group,index//stride+1,rig,loc,trans,speed,contacts)
        if index+stride==32:
            print(f'{group}: {32//stride} performances on {len(rigs)} rigs',flush=True)


if __name__=='__main__':
    main()
