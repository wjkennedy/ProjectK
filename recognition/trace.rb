# Run from Newtonology. Decode only the image checked below.
require 'digest'
require_relative '../../tools/views'
abort 'Different ROM layout' unless Digest::SHA256.hexdigest(ROM) ==
  '5d374ee71773fec7830f02540ff0be49dc747e458359b5ba81266fb88a872635'

# R1. Picker items share a frame map. Follow the commands rather than labels.
(0x433c10..0x433ec8).step(4) do |i|
  next unless u(i+8) == 0x433899
  item = frame(i)
  states = frame(item.fetch('commands')-1).map do |key, ref|
    config = frame(ref-1)
    state = {2 => 'off', 26 => 'on'}.fetch(config.fetch('recState'))
    "#{key}=#{state}/#{fmt(config.fetch('recSettings'))}"
  end
  puts '%06x %-17s %s' % [i, fmt(item.fetch('item')), states.join(' ')]
end

def branch(offset, pc, op)
  word = u(offset)
  raise 'unexpected branch' unless word >> 24 == op
  pc + 8 + 4 * (((word & 0xffffff) ^ 0x800000) - 0x800000)
end

# R2. These specific virtual slots alias a single physical page.
globals = frame(0x55e22c)
%w[MakeStrokeBundle PointsArrayToStroke Recognize RecognizePara RecognizePoly].each do |key|
  i = globals.fetch(key)-1
  f = frame(i)
  va = f.fetch('funcPtr')
  dst = branch(0x7000 + (va & 4095), va, 0xea)
  puts '%s/%d frame %06x VA %08x -> %06x' % [key, fmt(f.fetch('numArgs')), i, va, dst]
  raise unless key != 'Recognize' || dst == 0x361cc
end
[0x35dac, 0x35db0, 0x36104].each do |literal|
  puts '%06x -> %s' % [literal, fmt(u(u(u(literal))))]
end

# R3. Local translations are checked against function starts in the other image.
symbols = {}
File.foreach('vendor/Einstein/_Data_/demangled_symbols.txt') do |line|
  addr, name = line.strip.split("\t", 2)
  symbols[addr.hex] = name if name
end
[
  [0x361f0, 0x7000, 0x35cdc, 0x76c],
  [0x35d1c, 0x7000, 0x35458, 0x76c],
  [0x35e18, 0x7000, 0x1912f8, 0x1219c],
  [0x35e48, 0x7000, 0x1911a4, 0x1219c],
  [0x1a3b10, 0xc000, 0x1a5e58, 0x1219c],
  [0x1a5ec4, 0xc000, 0x1a5734, 0x1219c],
  [0x1a5efc, 0xc000, 0x1a5b28, 0x1219c],
  [0x1a5f24, 0xc000, 0x1a5974, 0x1219c]
].each do |site, page, expected, delta|
  va = branch(site, site, site == 0x361f0 ? 0xea : 0xeb)
  dst = branch(page + (va & 4095), va, 0xea)
  raise 'mismatched destination' unless dst == expected
  puts '%06x via %08x -> %06x %s' % [site, va, dst, symbols.fetch(dst+delta)]
end
near = symbols.keys.sort_by { |addr| (addr-0x1b7ff4).abs }.first(30)
puts "Rosetta prologue matches: #{near.count { |addr| ROM[addr-0x1219c,6].unpack1('H*') == 'e1a0c00de92d' }}/30"
