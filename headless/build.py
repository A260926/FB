"""Build the offline observer with counters in a disposable Eigen header copy."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory


def compile_observer(repo, observer, output, flags=()):
    with TemporaryDirectory(prefix='eigen-observer-') as directory:
        stage = Path(directory)
        shutil.copytree(repo/'vendor/eigen/Eigen',stage/'Eigen')
        memory = stage/'Eigen/src/Core/util/Memory.h'
        source = memory.read_text()
        for function in ('malloc','realloc'):
            identifier = f'std::{function}('
            if identifier not in source:
                raise ValueError(f'Eigen allocator changed: {identifier} absent')
            source = source.replace(identifier,f'::count_{function}(')
        memory.write_text(source)
        result = subprocess.run(
            [os.environ.get('CXX','c++'),'-std=c++14','-DNDEBUG','-O1','-w',*flags,
             '-I'+str(repo),'-I'+str(stage),'-I'+str(repo/'vendor/glm'),
             str(observer),'-o',str(output)],
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
        )
        if result.returncode:
            raise ValueError(f'Observer compilation failed: {result.stdout[-3500:]}')


if __name__=='__main__':
    compile_observer(Path(sys.argv[1]),Path(sys.argv[2]),Path(sys.argv[3]),sys.argv[4:])
