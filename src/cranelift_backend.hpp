#ifndef ODIN_CRANELIFT_BACKEND_HPP
#define ODIN_CRANELIFT_BACKEND_HPP

#include "cranelift_odin.h"

struct cbGenerator : LinkerData {
	Checker     *checker;
	CheckerInfo *info;
};

gb_internal bool cb_init_generator(cbGenerator *gen, Checker *c);
gb_internal bool cb_generate_code(cbGenerator *gen, CodeGenGlobalPlan const &plan);

#endif /* ODIN_CRANELIFT_BACKEND_HPP */
