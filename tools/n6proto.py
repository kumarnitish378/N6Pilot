"""UDP wire format shared by the tools - mirrors src/common/udp_proto.h and udp_chunk.c."""
import struct

FRAME_MAGIC = int.from_bytes(b"N6FR", "little")
RESULT_MAGIC = int.from_bytes(b"N6RS", "little")
HDR = struct.Struct("<IIHHHHBBHI")  # 24 bytes
RES_HDR = struct.Struct("<IIHH")    # 12 bytes
RES_DET = struct.Struct("<6H")      # 12 bytes
MAX_PAYLOAD = 1400

PIX_RGB888, PIX_RGB565, PIX_GRAY8, PIX_F32 = 1, 2, 3, 4
BYTES_PER_ELEM = {PIX_RGB888: 3, PIX_RGB565: 2, PIX_GRAY8: 1, PIX_F32: 4}


def send_chunked(sock, addr, frame_id, w, h, fmt, data):
    """Send `data` (bytes) as one frame of UDP chunks."""
    total = len(data)
    count = (total + MAX_PAYLOAD - 1) // MAX_PAYLOAD
    for i in range(count):
        chunk = data[i * MAX_PAYLOAD:(i + 1) * MAX_PAYLOAD]
        sock.sendto(HDR.pack(FRAME_MAGIC, frame_id, i, count, w, h, fmt, 0, len(chunk), total) + chunk, addr)


class Reassembler:
    """Collects chunks; feed() returns (frame_id, w, h, fmt, bytes, addr) when a frame completes.
    A frame with missing chunks is dropped as soon as a newer frame starts."""

    def __init__(self):
        self.cur = None      # [frame_id, w, h, fmt, total, count, buf, got, addr]
        self.dropped = 0

    def feed(self, pkt, addr):
        if len(pkt) < HDR.size:
            return None
        magic, fid, idx, cnt, w, h, fmt, _, plen, total = HDR.unpack_from(pkt)
        bpe = BYTES_PER_ELEM.get(fmt)
        if magic != FRAME_MAGIC or bpe is None or idx >= cnt or total != w * h * bpe:
            return None
        if len(pkt) < HDR.size + plen or idx * MAX_PAYLOAD + plen > total:
            return None
        if self.cur is None or self.cur[0] != fid:
            if self.cur is not None and len(self.cur[7]) < self.cur[5]:
                self.dropped += 1
            self.cur = [fid, w, h, fmt, total, cnt, bytearray(total), set(), addr]
        c = self.cur
        if idx in c[7]:
            return None
        off = idx * MAX_PAYLOAD
        c[6][off:off + plen] = pkt[HDR.size:HDR.size + plen]
        c[7].add(idx)
        if len(c[7]) < c[5]:
            return None
        self.cur = None
        return c[0], c[1], c[2], c[3], bytes(c[6]), c[8]


def parse_results(pkt):
    """Decode an "N6RS" packet -> (frame_id, [dict(cls, score, box=(x, y, w, h))]) or None."""
    if len(pkt) < RES_HDR.size:
        return None
    magic, fid, n, _ = RES_HDR.unpack_from(pkt)
    if magic != RESULT_MAGIC or len(pkt) < RES_HDR.size + n * RES_DET.size:
        return None
    dets = []
    for i in range(n):
        cls, score, x, y, w, h = RES_DET.unpack_from(pkt, RES_HDR.size + i * RES_DET.size)
        dets.append({"cls": cls, "score": score / 1000.0, "box": (x, y, w, h)})
    return fid, dets
