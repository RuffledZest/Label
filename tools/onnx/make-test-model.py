"""Writes tests/fixtures/onnx: tiny ONNX models for the voice helper's tests (M6).

add-mul.onnx
Inputs  x, y: float [1, 3]   n: int64 [1]
Outputs sum = x + y, product = x * y (float [1, 3]), same = n (int64 [1], Identity)

It checks the plumbing (loading a model, named inputs and outputs, float and int64 data), not
singing: real voices can't go in the repository.

speaker-mel.onnx, mel-wave.onnx
A voice and a vocoder that pass on what they are given: the "mel" is the speaker embedding of each
frame, the "waveform" is that mel. With an embedding as long as a frame, a phrase plays the numbers of
the speaker that sang it, so a test hears which one it was.

The files are written as raw protobuf, so nothing beyond Python itself is needed (no `onnx` package).
Usage: python tools/onnx/make-test-model.py
"""
import pathlib


def varint(n: int) -> bytes:
    out = bytearray()
    while True:
        byte = n & 0x7F
        n >>= 7
        out.append(byte | (0x80 if n else 0))
        if not n:
            return bytes(out)


def field_varint(number: int, value: int) -> bytes:
    return varint(number << 3) + varint(value)


def field_bytes(number: int, value: bytes) -> bytes:
    return varint((number << 3) | 2) + varint(len(value)) + value


def text(number: int, value: str) -> bytes:
    return field_bytes(number, value.encode())


FLOAT, INT64 = 1, 7  # TensorProto.DataType


def value_info(name: str, elem_type: int, dims: list[int | str]) -> bytes:
    shape = b"".join(field_bytes(1, text(2, d) if isinstance(d, str) else field_varint(1, d)) for d in dims)  # TensorShapeProto.dim{dim_value or dim_param}
    tensor_type = field_varint(1, elem_type) + field_bytes(2, shape)            # TypeProto.Tensor
    type_proto = field_bytes(1, tensor_type)                                    # TypeProto.tensor_type
    return text(1, name) + field_bytes(2, type_proto)                           # ValueInfoProto


def node(op: str, inputs: list[str], outputs: list[str], name: str) -> bytes:
    return b"".join(text(1, i) for i in inputs) + b"".join(text(2, o) for o in outputs) + text(3, name) + text(4, op)


graph = (
    field_bytes(1, node("Add", ["x", "y"], ["sum"], "add"))
    + field_bytes(1, node("Mul", ["x", "y"], ["product"], "mul"))
    + field_bytes(1, node("Identity", ["n"], ["same"], "identity"))
    + text(2, "label_test")
    + field_bytes(11, value_info("x", FLOAT, [1, 3]))
    + field_bytes(11, value_info("y", FLOAT, [1, 3]))
    + field_bytes(11, value_info("n", INT64, [1]))
    + field_bytes(12, value_info("sum", FLOAT, [1, 3]))
    + field_bytes(12, value_info("product", FLOAT, [1, 3]))
    + field_bytes(12, value_info("same", INT64, [1]))
)


def write(name: str, graph: bytes) -> None:
    model = (
        field_varint(1, 8)                                   # ir_version
        + text(2, "Label tests")                             # producer_name
        + field_bytes(7, graph)
        + field_bytes(8, text(1, "") + field_varint(2, 13))  # opset_import: default domain, opset 13
    )
    out = pathlib.Path(__file__).resolve().parents[2] / "tests" / "fixtures" / "onnx" / name
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(model)
    print(f"wrote {out} ({len(model)} bytes)")


def passes_on(source: str, result: str) -> bytes:
    shape = [1, "frames", "size"]
    return (
        field_bytes(1, node("Identity", [source], [result], "identity"))
        + text(2, "label_test")
        + field_bytes(11, value_info(source, FLOAT, shape))
        + field_bytes(12, value_info(result, FLOAT, shape))
    )


write("add-mul.onnx", graph)
write("speaker-mel.onnx", passes_on("spk_embed", "mel"))
write("mel-wave.onnx", passes_on("mel", "waveform"))
