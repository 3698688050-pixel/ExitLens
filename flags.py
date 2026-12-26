"""Optional asset regeneration from the original flagpack-core 2.1.0 npm tarball. MIT, Yummygum."""
import tarfile, re
from pathlib import Path
import pymupdf as pdf
from PIL import Image

root = Path(__file__).resolve().parent
pdf.TOOLS.mupdf_display_warnings(False)
with tarfile.open(root / 'vendor/flagpack-core-2.1.0.tgz') as archive, (root / 'flags.bin').open('wb') as out:
    for name in sorted(archive.getnames()):
        match = re.fullmatch(r'package/svg/l/([A-Z]{2})\.svg', name)
        if not match:
            continue
        with pdf.open(stream=archive.extractfile(name).read(), filetype='svg') as doc:
            p = doc[0].get_pixmap(matrix=pdf.Matrix(3, 3), alpha=False)
            image = Image.frombytes('RGB', (p.width, p.height), p.samples).resize((32,24), Image.Resampling.LANCZOS)
            out.write(match[1].encode('ascii') + image.tobytes('raw','BGR'))
    print(out.tell() // 2306, 'flags rendered')
