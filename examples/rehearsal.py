"""Generate a small BVH rehearsal clip to inspect import and curve extraction."""
import sys
from dataclasses import dataclass
from pathlib import Path
from time import process_time


@dataclass
class Clip:
    source: str
    rows: list
    columns: dict
    labels: list
    frame_time: float


def record(frames, joints, variation, newline='\n', final=True, blanks=False, duet=False):
    children = [[] for _ in range(joints)]
    roots = (0, 2) if duet else (0,)
    for index in range(1, joints):
        if index not in roots:
            children[(index-1)//3].append(index)
    rows = []
    lines = ['HIERARCHY']
    labels = []
    columns = {}
    current_column = 0

    def joint(index, depth):
        nonlocal current_column
        spaces = '  ' * depth
        if index in roots:
            label = ('Rig:Pelvis', 'Rig:Partner')[roots.index(index)]
        else:
            label = f'Rig:Bone{index:02d}'
        rotations = ('Zrotation','Xrotation','Yrotation')
        if (index + variation) % 3 == 1:
            rotations = rotations[1:] + rotations[:1]
        elif (index + variation) % 3 == 2:
            rotations = rotations[2:] + rotations[:2]
        axes = rotations
        if index in roots or (index + variation) % 5 == 0:
            axes = ('Xposition','Yposition','Zposition') + rotations
        labels.append(label)
        columns[label] = {axis: current_column+i for i,axis in enumerate(axes)}
        current_column += len(axes)
        kind = 'ROOT' if index in roots else 'JOINT'
        lines.extend((f'{spaces}{kind} {label}', spaces+'{',
                      spaces+'  OFFSET 0 7 0',
                      f'{spaces}  CHANNELS {len(axes)} '+' '.join(axes)))
        for child in children[index]:
            joint(child, depth+1)
        if not children[index]:
            lines.extend((spaces+'  End Site',spaces+'  {',
                          spaces+'    OFFSET 0 3 0',spaces+'  }'))
        lines.append(spaces+'}')

    for root in roots:
        joint(root,0)
    frame_time = 0.0125
    lines.extend(('MOTION',f'Frames: {frames}',f'Frame Time: {frame_time}'))
    for frame in range(frames):
        row = [str(((frame*113 + col*59 + variation*17) % 8191 - 4095) / 16)
               for col in range(current_column)]
        rows.append(row)
        lines.append('  '+'\t '.join(row))
        if blanks and frame % 7 == 3 and frame != frames-1:
            lines.append(' \t ')
    if blanks:
        lines.insert(2,' \t ')
    return Clip(newline.join(lines) + (newline if final else ''), rows,
                columns, labels, frame_time)


def main():
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
    from bvh import Bvh
    clip = record(81,29,4,newline='\r\n',final=False)
    start = process_time()
    motion = Bvh(clip.source)
    parse = process_time() - start
    missing = next(name for name in clip.labels[1:] if 'Xposition' not in clip.columns[name])
    try:
        print('Missing translation read:', motion.frame_joint_channel(12,missing,'Xposition'))
    except LookupError:
        print('Missing translation reported')
    start = process_time()
    for name in clip.labels[::3]:
        motion.frames_joint_channels(name, ('Zrotation','Xrotation','Yrotation'))
    read = process_time() - start
    print(f'Frames declared {motion.nframes}, available {len(motion.frames)}')
    print(f'Clip CPU {parse*1000:.2f} ms to import, {read*1000:.2f} ms to read curves')
    duet = record(3,17,2,duet=True)
    print(f'Duet bones expected {len(duet.labels)}, listed {len(Bvh(duet.source).get_joints())}')


if __name__ == '__main__':
    main()
