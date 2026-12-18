@tool
extends RefCounted

const EDGE := 128
const PALETTE_ENTRY := EDGE*EDGE*4+4
const HEADER := 16+87381*4
const HEIGHT_BYTES := 37*37*4
const PAGE_BYTES := HEIGHT_BYTES+33*33*8
const RECORD := PAGE_BYTES+32
const MAGIC := 0x33485247

static func rgba(image: Image) -> Image:
    if not image:
        return null
    var copy := image.duplicate() as Image
    if copy.is_compressed() and copy.decompress()!=OK:
        return null
    if copy.has_mipmaps():
        copy.clear_mipmaps()
    if copy.get_format()!=Image.FORMAT_RGBA8:
        copy.convert(Image.FORMAT_RGBA8)
    return copy

static func palette(assets: Object) -> PackedByteArray:
    var count: int = assets.get_texture_count()
    var bytes := PackedByteArray()
    if count>32:
        return bytes
    bytes.resize(4+count*PALETTE_ENTRY)
    bytes.encode_u32(0,count)
    for id in count:
        var asset = assets.get_texture_asset(id)
        var scale := 0.05
        var color := Color.WHITE
        var image: Image
        if asset:
            scale = maxf(0.0001,asset.get_uv_scale()*0.5)
            color = asset.get_albedo_color()
            var texture: Texture2D = asset.get_albedo_texture()
            if texture:
                image = rgba(texture.get_image())
                if not image:
                    return PackedByteArray()
        if not image:
            image = Image.create(EDGE,EDGE,false,Image.FORMAT_RGBA8)
            image.fill(Color.WHITE)
        if image.get_size()!=Vector2i(EDGE,EDGE):
            image.resize(EDGE,EDGE,Image.INTERPOLATE_LANCZOS)
        if color!=Color.WHITE:
            for y in EDGE:
                for x in EDGE:
                    image.set_pixel(x,y,image.get_pixel(x,y)*color)
        var offset := 4+PALETTE_ENTRY*id
        bytes.encode_float(offset,scale)
        var pixels := image.get_data()
        for i in EDGE*EDGE:
            bytes.encode_u32(offset+4+i*4,pixels.decode_u32(i*4))
    return bytes

static func digest(parts: Array) -> PackedByteArray:
    var context := HashingContext.new()
    context.start(HashingContext.HASH_SHA256)
    for part in parts:
        context.update(part)
    return context.finish().slice(0,16)

# Reuse requires both matching inputs and a valid payload. Keep the old file
# open only while compiling the replacement, so Windows can rename it.
var file: FileAccess
var count := 0
var directory := PackedByteArray()
var start := 0

func open(path: String):
    if not FileAccess.file_exists(path):
        return
    var input := FileAccess.open(path,FileAccess.READ)
    if not input or input.get_length()<HEADER+4 or input.get_32()!=MAGIC:
        return
    if input.get_32()!=8193 or input.get_32()!=37:
        return
    count = input.get_32()
    directory = input.get_buffer(HEADER-16)
    var layer_count := input.get_32()
    start = HEADER+4+layer_count*PALETTE_ENTRY
    if layer_count<=32 and count<=87381 and input.get_length()==start+count*RECORD:
        file = input

func reuse(id: int, key: PackedByteArray) -> PackedByteArray:
    if file:
        var record := directory.decode_u32(id*4)
        if record>0 and record<=count:
            file.seek(start+(record-1)*RECORD)
            if file.get_buffer(16)==key:
                var checksum := file.get_buffer(16)
                var data := file.get_buffer(PAGE_BYTES)
                if data.size()==PAGE_BYTES and digest([data])==checksum:
                    return data
    return PackedByteArray()
