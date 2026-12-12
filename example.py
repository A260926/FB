import io
import pyembroidery as pe


class Meter(io.BytesIO):
    calls = 0

    def write(self, data):
        self.calls += 1
        return super().write(data)


design = pe.EmbPattern()
design.add_thread("red")
design.stitch(1, 3)
design.stop()
design.stop()
for i in range(1700):
    design.stitch((-1)**i, (i % 3) - 1)
design.end()
target = Meter()
pe.write_jef(design, target)
target.seek(0)
restored = pe.read_jef(target)
print(f"pause_count={restored.count_stitch_commands(pe.STOP)} write_calls={target.calls}")
