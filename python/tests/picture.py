"""Reads the pictures the body renders: 8-bit RGBA PNGs, not interlaced, as WIC writes them. Rows are unfiltered only
as far down as a pixel is asked for."""
import struct
import zlib

signature = b"\x89PNG\r\n\x1a\n"


def paeth(left, up, upLeft):
  estimate = left + up - upLeft
  distances = (abs(estimate - left), abs(estimate - up), abs(estimate - upLeft))
  return (left, up, upLeft)[distances.index(min(distances))]


class Picture:
  def __init__(self, path):
    with open(path, "rb") as pictureFile:
      data = pictureFile.read()
    if not data.startswith(signature):
      raise ValueError(f"{path} is not a PNG")
    offset = len(signature)
    compressed = bytearray()
    while offset < len(data):
      length, kind = struct.unpack(">I4s", data[offset:offset + 8])
      chunk = data[offset + 8:offset + 8 + length]
      if kind == b"IHDR":
        self.width, self.height, depth, colorType, _, _, interlace = struct.unpack(">IIBBBBB", chunk)
        if (depth, colorType, interlace) != (8, 6, 0):
          raise ValueError(f"{path} is not 8-bit RGBA without interlacing")
      elif kind == b"IDAT":
        compressed += chunk
      offset += 12 + length
    self.raw = zlib.decompress(bytes(compressed))
    self.stride = self.width * 4
    self.rows = []

  def unfilterNextRow(self):
    stride = self.stride
    previous = self.rows[-1] if self.rows else bytearray(stride)
    start = len(self.rows) * (stride + 1)
    kind = self.raw[start]
    line = bytearray(self.raw[start + 1:start + 1 + stride])
    if kind == 1:
      for index in range(4, stride):
        line[index] = (line[index] + line[index - 4]) & 0xFF
    elif kind == 2:
      line = bytearray((value + up) & 0xFF for value, up in zip(line, previous))
    elif kind == 3:
      for index in range(stride):
        left = line[index - 4] if index >= 4 else 0
        line[index] = (line[index] + (left + previous[index]) // 2) & 0xFF
    elif kind == 4:
      for index in range(stride):
        left = line[index - 4] if index >= 4 else 0
        upLeft = previous[index - 4] if index >= 4 else 0
        line[index] = (line[index] + paeth(left, previous[index], upLeft)) & 0xFF
    elif kind != 0:
      raise ValueError(f"unknown PNG row filter {kind}")
    self.rows.append(line)

  def pixel(self, x, y):
    while len(self.rows) <= y:
      self.unfilterNextRow()
    return tuple(self.rows[y][x * 4:x * 4 + 4])
