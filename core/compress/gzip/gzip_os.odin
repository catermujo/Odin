#+build !js
package compress_gzip

import "core:bytes"
import "core:os"
import "core:compress/deflate"

// Decompresses a gzip file from a byte slice, a file or a `compress.Context`; deprecated
load :: proc{load_from_bytes, load_from_file, load_from_context}

/*
Decompresses a gzip file read from disk into a `bytes.Buffer`

*Allocates Using Provided Allocator*

Inputs:
- filename: The file's path
- output: Its buffer is replaced by the decompressed data
- expected_output_size: The exact output size, or -1 if unknown (default: -1)
- allocator: For the file's data, and for `output` if it has no allocator yet
  (default: context.allocator)

Returns:
- err: `.File_Not_Found` if the file can't be read, or as `deflate.decompress_gzip_from_bytes`
*/
@(deprecated="Use `os.read_entire_file` and `deflate.decompress_gzip` from `core:compress/deflate`")
load_from_file :: proc(filename: string, output: ^bytes.Buffer, expected_output_size := -1, allocator := context.allocator) -> (err: Error) {
	context.allocator = allocator

	file_data, file_err := os.read_entire_file(filename, allocator)
	defer delete(file_data)

	if file_err != nil {
		return E_General.File_Not_Found
	}
	return deflate.decompress_gzip_from_bytes(&output.buf, file_data, expected_output_size, allocator=allocator)
}
