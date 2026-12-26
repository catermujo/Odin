// NOTE(bill, 2026-10-08): Atomic memory ordering analysis
//
// Odin's atomics are modelled after the C11 atomics and threads memory model.
// Odin is also designed around futexes, which C11 does not have, as Odin is targeting modern systems and pretty
// much all modern systems have them and are designed around them too.
//
// This atomic analysis looks for atomics which cannot do what they ask for under that model.
// It runs once after every procedure body has been checked.
//
// Atomics are tracked per location, which is one of the following:
// - a global variables
// - a `@(static)`
// - a `@(thread_local)`
// - a struct field (one location shared by every value of that struct)
//
// The analysis will warn if one of the following things occur:
// - A release write which only relaxed loads read, or an acquire read of what only relaxed stores write, as nothing
//   pairs with it (a location only read-modify-written (e.g. a counter) is fine as is one whose address escapes)
// - A weak compare-exchange whose `ok` is ignored, as it can fail even when the value matches
// - A futex woken before it is written, as the waiter may go back to sleep
// - An `atomic_signal_fence` where an `atomic_thread_fence` would pair, as it only orders within its own thread
// - Atomics on a local which nothing else can reach (`volatile_*` was probably meant)
// - Atomics on a @(thread_local) whose address is never taken, as only its own thread can see it
// - Mixing `volatile_*` and atomic accesses of the same location, as a volatile access is not atomic
// - Dekker-style store-then-load pairs, unless .Seq_Cst orders both sides
// - Accessing the same location atomically with different sizes, which C11 leaves undefined
//
// A relaxed load acquires if an acquire fence may come after it:
//     Later in the procedure, in the same loop, in a `defer`, in a callee, or in a caller after the call).
//
// A relaxed store releases if a release fence may come before it.
//
// The analysis utilizes specific attributes to check for things.
// NOTE: None of these attributes affect code generation.
//
// @(futex=.Wait) / @(futex=.Wake), taking an `intrinsics.Futex_Operation`
// - The futex word is the first parameter, or the one named with @(futex_parameter="name")
//   - The parameter must also be a pointer to an integer (or a polymorphic type)
// - A wait is a relaxed load of the word, as the OS only compares it, and a wake accesses nothing
// - Neither escapes the word, nor counts towards the "atomics on a local" warning
//
// @(synchronizes=...), taking an `intrinsics.Atomic_Memory_Order` except for .Relaxed
// - The procedure acts as that ordering on its first argument, e.g. .Acquire for a lock, .Release for an unlock or
//   starting a thread, .Acq_Rel for a barrier
// - Only used by -vet-atomic-access, where a plain (non-atomic) read or write of an atomic location is an error,
//   unless it is:
//   - After an acquire with no release of the same object since, or
//   - A write before a release with no acquire of the same object in between
// - Only calls which are not deferred, in branches enclosing the access, count
// - An object is a variable and a field path (`&s.m` is `s` and `.m`), and two match when one contains the other
// - An object which cannot be worked out, e.g. a lock without arguments, may be anything
// - A try-lock is taken to always acquire
// - What a @(deferred_in=...) procedure defers, e.g. a guard's unlock, counts as a deferred call
//
// @(synchronizes_shared=...), as @(synchronizes=...) but for the shared side of a reader-writer lock
// - A shared acquire only covers plain reads, and a shared release publishes no writes
//
// A procedure with neither has one inferred from what it calls, releasing something before acquiring it is a release (an unlock).
// Still holding something when it returns is an acquire (a lock).
// An explicit attribute always wins.

struct AtomicUses {
	Ast *first;        // the first atomic operation of each, by position
	Ast *load;
	Ast *store;
	Ast *asks_acquire; // explicitly, in a file with the analysis
	Ast *asks_release;
	Ast *smallest;     // the first of the smallest size, and of the largest
	Ast *largest;
	bool acquires;     // by any read, including with seq_cst ordering or a fence
	bool releases;
	bool escaped;
};

// one arm of a branch, of which only one runs
struct AtomicArm {
	Ast *branch;
	i32  arm;
};

struct AtomicPlace {
	Ast *            loop;     // the outermost loop it is within
	Slice<AtomicArm> arms;     // the branches it is within, outermost first
	bool             deferred;
	bool             discards; // its second result, as a statement or into `_`
};

struct AtomicCFGNode {
	Ast *      call;
	Array<i32> succs;
	bool       has_in;
};

struct AtomicCFG {
	Array<AtomicCFGNode> nodes;
	PtrMap<Ast *, i32>   call_node;
};

struct AtomicCFGTarget {
	String label;
	i32    break_target;
	i32    continue_target;
	bool   unlabeled_break;
};

struct AtomicCFGBuilder {
	AtomicCFG *            cfg;
	i32                    curr;
	i32                    fallthrough;
	Array<AtomicCFGTarget> targets;
};

struct AtomicProcedure {
	DeclInfo *                 decl;
	Array<Ast *>               acquires;        // its fences with acquire ordering
	Array<Ast *>               releases;        // and with release ordering
	Array<Ast *>               signal_acquires; // likewise, its signal fences
	Array<Ast *>               signal_releases;
	PtrMap<Ast *, AtomicPlace> places;          // of each call within it
	AtomicCFG                  cfg;
	bool                       cfg_built;
};

struct AtomicLocal {
	DeclInfo *decl;
	i32       count;
	i32       addressed;
	Ast *     first;
};

struct AtomicSite {
	Entity *  location;
	Ast *     call;
	DeclInfo *decl;
};

enum AtomicReportKind : u8 {
	AtomicReport_Invalid,
	AtomicReport_Release,     // written with release ordering, which nothing acquires
	AtomicReport_Acquire,     // read with acquire ordering, which nothing releases
	AtomicReport_WeakIgnored, // a weak compare-exchange whose second result is not used
	AtomicReport_WakeEarly,   // a futex woken before it is written
	AtomicReport_Local,       // atomics on a local which nothing else can access
	AtomicReport_Volatile,    // a volatile access of what is accessed atomically
	AtomicReport_ThreadLocal, // atomics on a @(thread_local) which only its own thread can access
	AtomicReport_StoreLoad,   // a store followed by a load of something else, and the reverse elsewhere
	AtomicReport_MixedSize,   // accessed atomically with different sizes
};

struct AtomicReport {
	AtomicReportKind kind;
	Ast *            site;
	Ast *            other; // what would pair with it, the write after the wake, or the reverse store
};

struct AtomicAccess {
	Entity *  location;
	i64       index;
	Ast *     call;
	DeclInfo *decl;
	bool      store;
	bool      seq_cst;
};

struct AtomicStoreLoad {
	AtomicAccess const *store;
	AtomicAccess const *load;
};

// where something is, within the branches of its procedure
struct AtomicAt {
	Ast *            node;
	Slice<AtomicArm> arms;
};

struct AtomicObject {
	Entity *root; // NULL when not known, e.g. without arguments
	String  path;
};

struct AtomicSync {
	Ast *                 call;
	TokenPos              pos;
	Slice<AtomicArm>      arms;
	AtomicObject          object;
	OdinAtomicMemoryOrder order;
	bool                  shared;     // only reads
	bool                  deferred;
	bool                  scope_exit; // synthetic release emitted where a deferred unlock runs at scope close
};

struct AtomicExit {
	isize            syncs;
	Slice<AtomicArm> arms;
};

struct AtomicEffect {
	i32                   param;  // the parameter `object.path` is within, or -1 for a global `object`
	AtomicObject          object;
	OdinAtomicMemoryOrder order;
	bool                  shared;
};

struct AtomicScan {
	Array<AtomicAt>   reads;  // plain reads and writes of what is accessed atomically
	Array<AtomicAt>   writes;
	Array<AtomicAt>   guarded_reads;
	Array<AtomicAt>   guarded_writes;
	bool              check_guarded;
	Array<AtomicSync> syncs;
	Array<AtomicSync> scope_defers;

	PtrMap<Ast *, AtomicPlace> *places; // NULL when not used
	AtomicPlace                 place;
	Array<AtomicArm>            arms;

	PtrMap<Entity *, AtomicLocal> *locals; // NULL when not used

	Array<AtomicExit>  *exits;     // NULL when not used
	PtrSet<DeclInfo *> *inferring; // what may reach a call which synchronizes, NULL when not used
};

struct AtomicCallers {
	Checker *                              c;
	bool                                   found;
	PtrMap<DeclInfo *, Array<DeclInfo *> > map;
};

gb_global PtrMap<Entity *, AtomicUses> atomic_uses;
gb_global PtrMap<DeclInfo *, Slice<AtomicEffect> > atomic_effects; // with -vet-atomic-access
gb_global bool atomic_has_guarded;


gb_internal void check_atomic_scan        (AtomicScan *s, Ast *node, bool addr);
gb_internal void check_atomic_scan_arm    (AtomicScan *s, Ast *branch, i32 arm, Ast *node);
gb_internal void check_atomic_scan_clauses(AtomicScan *s, Ast *node, Ast *body);
gb_internal void check_atomic_infer       (PtrSet<DeclInfo *> *inferring, DeclInfo *decl);
gb_internal bool check_atomic_encloses    (Slice<AtomicArm> const &outer, Slice<AtomicArm> const &inner);

gb_internal Entity *check_atomic_field(Type *t, String const &name, UsingPath const *path=nullptr) {
	t = base_type(type_deref(t));
	if (t == nullptr || t->kind != Type_Struct || using_path_contains(path, t)) {
		return nullptr;
	}
	UsingPath here = {t, path};
	for (Entity *f : t->Struct.fields) {
		if (f->token.string == name) {
			return f;
		}
	}
	for (Entity *f : t->Struct.fields) {
		if ((f->flags & EntityFlag_Using) == 0) {
			continue;
		}
		if (Entity *found = check_atomic_field(f->type, name, &here)) {
			return found;
		}
	}
	return nullptr;
}

// what an atomic operation on `&expr` is on, if anything
gb_internal Entity *check_atomic_location(Ast *expr) {
	for (;;) {
		expr = unparen_expr(expr);
		switch (expr->kind) {
		case_ast_node(i, Ident, expr);
			Entity *e = entity_of_node(expr);
			if (e == nullptr || e->kind != Entity_Variable) {
				return nullptr;
			}
			if (e->using_parent != nullptr) {
				return check_atomic_field(e->using_parent->type, e->token.string);
			}
			if (!e->Variable.is_global && (e->flags & EntityFlag_Static) == 0) {
				return nullptr;
			}
			return e;
		case_end;

		case_ast_node(se, SelectorExpr, expr);
			if (se->swizzle_count > 0 || se->is_bit_field) {
				return nullptr;
			}
			Entity *pkg = entity_of_node(se->expr);
			if (pkg != nullptr && pkg->kind == Entity_ImportName) {
				expr = se->selector;
				continue;
			}
			Entity *f = entity_of_node(se->selector);
			if (f == nullptr || f->kind != Entity_Variable || (f->flags & EntityFlag_Field) == 0) {
				return nullptr;
			}
			return f;
		case_end;

		case_ast_node(ie, IndexExpr, expr);
			// an element of an array is within it, but not one of a slice, as it may be reached through any copy of it
			Type *t = base_type(ie->expr->tav.type);
			if (t == nullptr || (t->kind != Type_Array && t->kind != Type_EnumeratedArray && t->kind != Type_FixedCapacityDynamicArray)) {
				return nullptr;
			}
			expr = ie->expr;
		case_end;

		default:
			return nullptr;
		}
	}
}

gb_internal i64 check_atomic_index(Ast *expr) {
	expr = unparen_expr(expr);
	if (expr->kind != Ast_IndexExpr) {
		return -1;
	}
	ast_node(ie, IndexExpr, expr);
	Type *t = base_type(ie->expr->tav.type);
	if (t == nullptr || (t->kind != Type_Array && t->kind != Type_EnumeratedArray && t->kind != Type_FixedCapacityDynamicArray)) {
		return -1;
	}
	if (unparen_expr(ie->expr)->kind == Ast_IndexExpr) {
		return -1;
	}
	if (ie->index->tav.mode == Addressing_Constant && ie->index->tav.value().kind == ExactValue_Integer) {
		i64 idx = exact_value_to_i64(ie->index->tav.value());
		return idx >= 0 ? idx : -1;
	}
	return -1;
}

gb_internal Entity *check_atomic_local(Ast *expr) {
	for (;;) {
		expr = unparen_expr(expr);
		switch (expr->kind) {
		case_ast_node(i, Ident, expr);
			Entity *e = entity_of_node(expr);
			if (e == nullptr || e->kind != Entity_Variable) {
				return nullptr;
			}
			if (e->using_parent != nullptr) {
				// a field brought in by `using`, within what it was applied to, unless that is a pointer
				if (is_type_pointer(e->using_parent->type)) {
					return nullptr;
				}
				e = e->using_parent;
			}
			if ((e->flags & EntityFlag_Param) != 0 || !is_entity_local_variable(e)) {
				return nullptr;
			}
			return e;
		case_end;

		case_ast_node(se, SelectorExpr, expr);
			if (is_type_pointer(se->expr->tav.type)) {
				return nullptr;
			}
			expr = se->expr;
		case_end;

		case_ast_node(ie, IndexExpr, expr);
			Type *t = base_type(ie->expr->tav.type);
			if (t == nullptr || (t->kind != Type_Array && t->kind != Type_EnumeratedArray && t->kind != Type_FixedCapacityDynamicArray)) {
				return nullptr;
			}
			expr = ie->expr;
		case_end;

		default:
			return nullptr;
		}
	}
}

gb_internal void check_atomic_address_taken(AtomicScan *s, Ast *expr) {
	// by `&`, slicing, or iterating by reference
	// which a call like `x->f()` is too, as `&x` is its first argument
	if (s->locals == nullptr) {
		return;
	}
	if (Entity *l = check_atomic_local(expr)) {
		if (AtomicLocal *local = map_get(s->locals, l)) {
			local->addressed += 1;
		}
	}
}

gb_internal Ast *check_atomic_call_argument(Ast *call, Entity *proc, isize index) {
	ast_node(ce, CallExpr, call);
	Type *pt = base_type(proc->type);
	if (pt->kind != Type_Proc || pt->Proc.params == nullptr || index >= pt->Proc.params->Tuple.variables.count) {
		return nullptr;
	}
	String name = pt->Proc.params->Tuple.variables[index]->token.string;
	for (Ast *a : ce->args) {
		if (a->kind == Ast_FieldValue && a->FieldValue.field->kind == Ast_Ident && a->FieldValue.field->Ident.token.string == name) {
			return a->FieldValue.value;
		}
	}
	if (index < ce->args.count && ce->args[index]->kind != Ast_FieldValue) {
		return ce->args[index];
	}
	return nullptr;
}

gb_internal Ast *check_atomic_call_pointer(Ast *call) {
	ast_node(ce, CallExpr, call);
	Entity *e = entity_of_node(ce->proc);
	if (e != nullptr && e->kind == Entity_Procedure && entity_procedure_cold(e)->futex != ProcedureFutex_None) {
		return check_atomic_call_argument(call, e, entity_procedure_cold(e)->futex_parameter);
	}
	if (ce->args.count > 0) {
		return ce->args[0];
	}
	return nullptr;
}

gb_internal AtomicObject check_atomic_object(Ast *expr) {
	expr = unparen_expr(expr);
	switch (expr->kind) {
	case_ast_node(ue, UnaryExpr, expr);
		if (ue->op.kind == Token_And) {
			return check_atomic_object(ue->expr);
		}
	case_end;

	case_ast_node(de, DerefExpr, expr);
		return check_atomic_object(de->expr);
	case_end;

	case_ast_node(i, Ident, expr);
		Entity *e = entity_of_node(expr);
		if (e == nullptr || e->kind != Entity_Variable) {
			break;
		}
		if (e->using_parent != nullptr) {
			return AtomicObject{e->using_parent, concatenate_strings(temporary_allocator(), str_lit("."), e->token.string)};
		}
		return AtomicObject{e, {}};
	case_end;

	case_ast_node(se, SelectorExpr, expr);
		Entity *pkg = entity_of_node(se->expr);
		if (pkg != nullptr && pkg->kind == Entity_ImportName) {
			return check_atomic_object(se->selector);
		}
		AtomicObject o = check_atomic_object(se->expr);
		if (o.root != nullptr && se->selector->kind == Ast_Ident) {
			o.path = concatenate3_strings(temporary_allocator(), o.path, str_lit("."), se->selector->Ident.token.string);
			return o;
		}
	case_end;

	case_ast_node(ie, IndexExpr, expr);
		AtomicObject o = check_atomic_object(ie->expr);
		if (o.root != nullptr) {
			gbString index = expr_to_string_exact(ie->index);
			o.path = concatenate3_strings(temporary_allocator(), o.path, str_lit("["), make_string_c(index));
			o.path = concatenate_strings(temporary_allocator(), o.path, str_lit("]"));
			gb_string_free(index);
			return o;
		}
	case_end;
	}
	return {};
}

gb_internal bool check_atomic_same_object(AtomicObject const &a, AtomicObject const &b) {
	if (a.root == nullptr || b.root == nullptr) {
		return a.root == b.root;
	}
	if (a.root != b.root) {
		return false;
	}
	String outer = a.path;
	String inner = b.path;
	if (outer.len > inner.len) {
		gb_swap(String, outer, inner);
	}
	if (!string_starts_with(inner, outer)) {
		return false;
	}
	return inner.len == outer.len || inner[outer.len] == '.' || inner[outer.len] == '[';
}

gb_internal bool check_atomic_may_be_same_object(AtomicObject const &a, AtomicObject const &b) {
	return a.root == nullptr || b.root == nullptr || check_atomic_same_object(a, b);
}

gb_internal Ast *check_atomic_call_address(Ast *call) {
	Ast *arg = check_atomic_call_pointer(call);
	if (arg == nullptr) {
		return nullptr;
	}
	return check_atomic_address_of(arg);
}

gb_internal i64 check_atomic_call_size(Ast *call) {
	return type_size_of(type_deref(check_atomic_call_pointer(call)->tav.type));
}

gb_internal void check_atomic_sized(Ast **site, Ast *call, bool largest) {
	if (*site == nullptr) {
		*site = call;
		return;
	}
	i64 size = check_atomic_call_size(call);
	i64 other = check_atomic_call_size(*site);
	if ((largest && size > other) || (!largest && size < other) || (size == other && token_pos_cmp(ast_token(call).pos, ast_token(*site).pos) < 0)) {
		*site = call;
	}
}

gb_internal void check_atomic_first(Ast **site, Ast *call) {
	if (*site == nullptr || token_pos_cmp(ast_token(call).pos, ast_token(*site).pos) < 0) {
		*site = call;
	}
}

gb_internal OdinAtomicMemoryOrder check_atomic_order_of(Ast *expr) {
	return cast(OdinAtomicMemoryOrder)exact_value_to_i64(expr->tav.value());
}

gb_internal bool check_atomic_order_acquires(OdinAtomicMemoryOrder order) {
	switch (order) {
	case OdinAtomicMemoryOrder_consume:
	case OdinAtomicMemoryOrder_acquire:
	case OdinAtomicMemoryOrder_acq_rel:
	case OdinAtomicMemoryOrder_seq_cst:
		return true;
	}
	return false;
}

gb_internal bool check_atomic_order_releases(OdinAtomicMemoryOrder order) {
	switch (order) {
	case OdinAtomicMemoryOrder_release:
	case OdinAtomicMemoryOrder_acq_rel:
	case OdinAtomicMemoryOrder_seq_cst:
		return true;
	}
	return false;
}

gb_internal bool check_atomic_may_precede(AtomicProcedure *p, Ast *a, Ast *b) {
	// NOTE(bill) Check to see whether both (within a procedure) `a` may run before `b`

	AtomicPlace *pa = map_get(&p->places, a);
	AtomicPlace *pb = map_get(&p->places, b);
	if (pa == nullptr || pb == nullptr || pa->deferred || pb->deferred) {
		return true;
	}
	if (pa->loop != nullptr && pa->loop == pb->loop) {
		return true;
	}

	isize n = gb_min(pa->arms.count, pb->arms.count);
	for (isize i = 0; i < n; i++) {
		if (pa->arms[i].branch != pb->arms[i].branch) {
			break;
		}
		if (pa->arms[i].arm != pb->arms[i].arm) {
			return false;
		}
	}
	return token_pos_cmp(ast_token(a).pos, ast_token(b).pos) < 0;
}

gb_internal bool check_atomic_fenced(AtomicProcedure *p, Array<Ast *> const &fences, Ast *call, bool acquire) {
	// Whether an acquire fence may run after a call or a release fence before it
	for (Ast *fence : fences) {
		if (acquire && check_atomic_may_precede(p, call, fence)) {
			return true;
		}
		if (!acquire && check_atomic_may_precede(p, fence, call)) {
			return true;
		}
	}
	return false;
}

gb_internal void check_atomic_discard(AtomicScan *s, Ast *expr) {
	expr = unparen_expr(expr);
	if (s->places == nullptr || expr->kind != Ast_CallExpr) {
		return;
	}
	if (AtomicPlace *place = map_get(s->places, expr)) {
		place->discards = true;
	}
}

gb_internal AtomicProcedure *check_atomic_procedure(PtrMap<DeclInfo *, AtomicProcedure> *procedures, DeclInfo *decl) {
	if (AtomicProcedure *p = map_get(procedures, decl)) {
		return p;
	}
	AtomicProcedure p = {};
	p.decl            = decl;
	p.acquires        = array_make<Ast *>(temporary_allocator(), 0, 0);
	p.releases        = array_make<Ast *>(temporary_allocator(), 0, 0);
	p.signal_acquires = array_make<Ast *>(temporary_allocator(), 0, 0);
	p.signal_releases = array_make<Ast *>(temporary_allocator(), 0, 0);

	if (decl->proc->proc_info != nullptr) {
		AtomicScan s = {};
		s.reads  = array_make<AtomicAt>  (temporary_allocator(), 0, 0);
		s.writes = array_make<AtomicAt>  (temporary_allocator(), 0, 0);
		s.syncs  = array_make<AtomicSync>(temporary_allocator(), 0, 0);
		s.scope_defers = array_make<AtomicSync>(temporary_allocator(), 0, 0);
		s.arms   = array_make<AtomicArm> (temporary_allocator(), 0, 0);
		s.places = &p.places;
		check_atomic_scan(&s, decl->proc->proc_info->body, false);
	}

	map_set(procedures, decl, p);

	return map_get(procedures, decl);
}

gb_internal void check_atomic_cover(PtrSet<DeclInfo *> *covered, DeclInfo *decl) {
	if (ptr_set_update(covered, decl)) {
		return;
	}
	auto stack = array_make<DeclInfo *>(temporary_allocator(), 0, 16);
	array_add(&stack, decl);
	while (stack.count > 0) {
		DeclInfo *d = array_pop(&stack);
		FOR_PTR_SET(e, d->deps) {
			if (e->kind == Entity_Procedure && e->decl_info != nullptr && !ptr_set_update(covered, e->decl_info)) {
				array_add(&stack, e->decl_info);
			}
		}
	}
}

gb_internal bool check_atomic_reaches_fence(PtrMap<DeclInfo *, AtomicProcedure> *procedures, DeclInfo *decl, bool acquire) {
	PtrSet<DeclInfo *> reached = {};
	check_atomic_cover(&reached, decl);
	bool fenced = false;
	for (auto const &entry : *procedures) {
		bool has_fence = (acquire && entry.value.acquires.count > 0) || (!acquire && entry.value.releases.count > 0);
		fenced |= has_fence && ptr_set_exists(&reached, entry.key);
	}
	ptr_set_destroy(&reached);
	return fenced;
}

gb_internal bool check_atomic_fence_around(PtrMap<DeclInfo *, AtomicProcedure> *procedures, AtomicProcedure *p, Ast *call, bool acquire) {
	for (auto const &place : p->places) {
		Entity *e = entity_of_node(place.key->CallExpr.proc);
		if (e == nullptr || e->kind != Entity_Procedure || e->decl_info == nullptr) {
			continue;
		}
		if ((acquire && !check_atomic_may_precede(p, call, place.key)) || (!acquire && !check_atomic_may_precede(p, place.key, call))) {
			continue;
		}
		if (check_atomic_reaches_fence(procedures, e->decl_info, acquire)) {
			return true;
		}
	}
	return false;
}

gb_internal PtrMap<DeclInfo *, Array<DeclInfo *> > *check_atomic_callers(AtomicCallers *callers) {
	if (!callers->found) {
		callers->found = true;
		for (PerThreadArraySlot<ProcInfo *> &slot : callers->c->info.checked_bodies_queue.slots) {
			for (ProcInfo *pi : slot.array) {
				if (pi->decl == nullptr) {
					continue;
				}
				FOR_PTR_SET(e, pi->decl->deps) {
					if (e->kind != Entity_Procedure || e->decl_info == nullptr) {
						continue;
					}
					Array<DeclInfo *> *found = map_get(&callers->map, e->decl_info);
					if (found == nullptr) {
						map_set(&callers->map, e->decl_info, array_make<DeclInfo *>(temporary_allocator(), 0, 4));
						found = map_get(&callers->map, e->decl_info);
					}
					array_add(found, pi->decl);
				}
			}
		}
	}
	return &callers->map;
}

gb_internal bool check_atomic_fence_called_by(PtrMap<DeclInfo *, AtomicProcedure> *procedures, AtomicCallers *callers, DeclInfo *decl, bool acquire) {
	PtrMap<DeclInfo *, Array<DeclInfo *> > *map = check_atomic_callers(callers);
	auto queue = array_make<DeclInfo *>(temporary_allocator(), 0, 16);
	PtrSet<DeclInfo *> visited = {};
	array_add(&queue, decl);
	ptr_set_add(&visited, decl);
	bool fenced = false;
	for (isize i = 0; i < queue.count && !fenced; i++) {
		DeclInfo *callee = queue[i];
		Array<DeclInfo *> *found = map_get(map, callee);
		if (found == nullptr) {
			continue;
		}
		for (DeclInfo *caller : *found) {
			AtomicProcedure *p = check_atomic_procedure(procedures, caller);
			for (auto const &place : p->places) {
				Entity *e = entity_of_node(place.key->CallExpr.proc);
				if (e != nullptr && e->kind == Entity_Procedure && e->decl_info == callee && check_atomic_fence_around(procedures, p, place.key, acquire)) {
					fenced = true;
				}
			}
			if (!ptr_set_update(&visited, caller)) {
				array_add(&queue, caller);
			}
		}
	}
	ptr_set_destroy(&visited);
	return fenced;
}

gb_internal bool check_atomic_fence_called(PtrMap<DeclInfo *, AtomicProcedure> *procedures, AtomicCallers *callers, Array<AtomicSite> const &sites, Entity *location, bool acquire) {
	for (AtomicSite const &site : sites) {
		if (site.location != location) {
			continue;
		}
		AtomicProcedure *p = check_atomic_procedure(procedures, site.decl);
		if (check_atomic_fence_around(procedures, p, site.call, acquire) || check_atomic_fence_called_by(procedures, callers, site.decl, acquire)) {
			return true;
		}
	}
	return false;
}

gb_internal Entity *check_atomic_barrier_location(PtrMap<Ast *, Entity *> *rmw_barriers, Ast *call) {
	if (Entity **rmw = map_get(rmw_barriers, call)) {
		return *rmw;
	}
	Ast *proc_expr = unparen_expr(call->CallExpr.proc);
	Entity *e = entity_of_node(proc_expr);
	if (e == nullptr || e->kind != Entity_Procedure) {
		return nullptr;
	}
	OdinAtomicMemoryOrder sync_order = cast(OdinAtomicMemoryOrder)entity_procedure_cold(e)->synchronizes;
	if (!check_atomic_order_acquires(sync_order) || entity_procedure_cold(e)->synchronizes_shared) {
		return nullptr;
	}
	Ast *arg = check_atomic_call_argument(call, e, 0);
	if (arg == nullptr) {
		return nullptr;
	}
	arg = unparen_expr(arg);
	if (arg->kind == Ast_UnaryExpr && arg->UnaryExpr.op.kind == Token_And) {
		return check_atomic_location(arg->UnaryExpr.expr);
	}
	return check_atomic_location(arg);
}

gb_internal String check_atomic_label_name(Ast *label) {
	if (label == nullptr) {
		return {};
	}
	if (label->kind == Ast_Ident) {
		return label->Ident.token.string;
	}
	if (label->kind == Ast_Label) {
		return check_atomic_label_name(label->Label.name);
	}
	return {};
}

gb_internal i32 check_atomic_cfg_node(AtomicCFG *cfg, Ast *call=nullptr) {
	i32 idx = cast(i32)cfg->nodes.count;
	array_add(&cfg->nodes, AtomicCFGNode{call, array_make<i32>(temporary_allocator(), 0, 0), false});
	return idx;
}

gb_internal void check_atomic_cfg_edge(AtomicCFG *cfg, i32 from, i32 to) {
	if (from < 0 || to < 0) {
		return;
	}
	for (i32 s : cfg->nodes[from].succs) {
		if (s == to) {
			return;
		}
	}
	array_add(&cfg->nodes[from].succs, to);
	cfg->nodes[to].has_in = true;
}

gb_internal i32 check_atomic_cfg_find_target(AtomicCFGBuilder *b, Ast *label, bool is_continue) {
	if (label != nullptr) {
		String name = check_atomic_label_name(label);
		for (isize i = b->targets.count - 1; i >= 0; i--) {
			AtomicCFGTarget const &t = b->targets[i];
			if (t.label == name) {
				return is_continue ? t.continue_target : t.break_target;
			}
		}
		return -1;
	}
	for (isize i = b->targets.count - 1; i >= 0; i--) {
		AtomicCFGTarget const &t = b->targets[i];
		if (is_continue) {
			if (t.continue_target >= 0) {
				return t.continue_target;
			}
		} else {
			if (t.unlabeled_break && t.break_target >= 0) {
				return t.break_target;
			}
		}
	}
	return -1;
}

gb_internal void check_atomic_cfg_build(AtomicCFGBuilder *b, Ast *node);

gb_internal void check_atomic_cfg_build_switch(AtomicCFGBuilder *b, Ast *label, Ast *body) {
	AtomicCFG *cfg = b->cfg;
	i32 dispatch = b->curr;
	i32 after = check_atomic_cfg_node(cfg);
	array_add(&b->targets, AtomicCFGTarget{check_atomic_label_name(label), after, -1, true});

	if (body != nullptr && body->kind == Ast_BlockStmt) {
		Slice<Ast *> const &clauses = body->BlockStmt.stmts;
		Array<i32> case_entries = array_make<i32>(temporary_allocator(), 0, clauses.count);
		for_array(k, clauses) {
			array_add(&case_entries, check_atomic_cfg_node(cfg));
		}

		i32 cond_curr = dispatch;
		isize default_idx = -1;
		for_array(k, clauses) {
			if (clauses[k]->kind != Ast_CaseClause) {
				continue;
			}
			ast_node(cc, CaseClause, clauses[k]);
			if (cc->list.count == 0) {
				default_idx = k;
				continue;
			}
			b->curr = cond_curr;
			for (Ast *expr : cc->list) {
				check_atomic_cfg_build(b, expr);
			}
			check_atomic_cfg_edge(cfg, b->curr, case_entries[k]);
			cond_curr = b->curr;
		}
		if (default_idx >= 0) {
			check_atomic_cfg_edge(cfg, cond_curr, case_entries[default_idx]);
		} else {
			check_atomic_cfg_edge(cfg, cond_curr, after);
		}

		for_array(k, clauses) {
			if (clauses[k]->kind != Ast_CaseClause) {
				continue;
			}
			ast_node(cc, CaseClause, clauses[k]);
			i32 prev_ft = b->fallthrough;
			b->fallthrough = (k + 1 < clauses.count) ? case_entries[k + 1] : -1;
			b->curr = cfg->nodes[case_entries[k]].has_in ? case_entries[k] : -1;
			for (Ast *stmt : cc->stmts) {
				check_atomic_cfg_build(b, stmt);
			}
			check_atomic_cfg_edge(cfg, b->curr, after);
			b->fallthrough = prev_ft;
		}
	} else {
		check_atomic_cfg_build(b, body);
		check_atomic_cfg_edge(cfg, b->curr, after);
	}

	array_pop(&b->targets);
	b->curr = cfg->nodes[after].has_in ? after : -1;
}

gb_internal void check_atomic_cfg_build(AtomicCFGBuilder *b, Ast *node) {
	if (b->curr < 0 || node == nullptr || node->tav.mode == Addressing_Constant || node->tav.mode == Addressing_Type) {
		return;
	}
	AtomicCFG *cfg = b->cfg;

	switch (node->kind) {
	case_ast_node(pe, ParenExpr, node);
		check_atomic_cfg_build(b, pe->expr);
	case_end;

	case_ast_node(ue, UnaryExpr, node);
		check_atomic_cfg_build(b, ue->expr);
	case_end;

	case_ast_node(be, BinaryExpr, node);
		if (be->op.kind == Token_CmpAnd || be->op.kind == Token_CmpOr) {
			check_atomic_cfg_build(b, be->left);
			if (b->curr >= 0) {
				i32 after_left = b->curr;
				i32 join = check_atomic_cfg_node(cfg);
				check_atomic_cfg_edge(cfg, after_left, join);
				check_atomic_cfg_build(b, be->right);
				check_atomic_cfg_edge(cfg, b->curr, join);
				b->curr = cfg->nodes[join].has_in ? join : -1;
			}
		} else {
			check_atomic_cfg_build(b, be->left);
			check_atomic_cfg_build(b, be->right);
		}
	case_end;

	case_ast_node(se, SelectorExpr, node);
		Entity *pkg = entity_of_node(se->expr);
		if (pkg != nullptr && pkg->kind == Entity_ImportName) {
			break;
		}
		check_atomic_cfg_build(b, se->expr);
	case_end;

	case_ast_node(ie, IndexExpr, node);
		check_atomic_cfg_build(b, ie->expr);
		check_atomic_cfg_build(b, ie->index);
	case_end;

	case_ast_node(mie, MatrixIndexExpr, node);
		check_atomic_cfg_build(b, mie->expr);
		check_atomic_cfg_build(b, mie->row_index);
		check_atomic_cfg_build(b, mie->column_index);
	case_end;

	case_ast_node(de, DerefExpr, node);
		check_atomic_cfg_build(b, de->expr);
	case_end;

	case_ast_node(se, SliceExpr, node);
		check_atomic_cfg_build(b, se->expr);
		check_atomic_cfg_build(b, se->low);
		check_atomic_cfg_build(b, se->high);
	case_end;

	case_ast_node(ce, CallExpr, node);
		Ast *proc = unparen_expr(ce->proc);
		if (proc->tav.mode != Addressing_Type && proc->tav.mode != Addressing_Builtin) {
			check_atomic_cfg_build(b, proc);
		}
		for (Ast *arg : ce->args) {
			check_atomic_cfg_build(b, arg);
		}
		if (b->curr >= 0) {
			i32 n = check_atomic_cfg_node(cfg, node);
			check_atomic_cfg_edge(cfg, b->curr, n);
			map_set(&cfg->call_node, node, n);
			b->curr = n;
		}
	case_end;

	case_ast_node(sce, SelectorCallExpr, node);
		check_atomic_cfg_build(b, sce->call);
	case_end;

	case_ast_node(el, Ellipsis, node);
		check_atomic_cfg_build(b, el->expr);
	case_end;

	case_ast_node(cl, CompoundLit, node);
		for (Ast *elem : cl->elems) {
			check_atomic_cfg_build(b, elem);
		}
	case_end;

	case_ast_node(fv, FieldValue, node);
		check_atomic_cfg_build(b, fv->value);
	case_end;

	case_ast_node(te, TernaryIfExpr, node);
		check_atomic_cfg_build(b, te->cond);
		if (b->curr >= 0) {
			i32 br = b->curr;
			i32 join = check_atomic_cfg_node(cfg);
			b->curr = br;
			check_atomic_cfg_build(b, te->x);
			check_atomic_cfg_edge(cfg, b->curr, join);
			b->curr = br;
			check_atomic_cfg_build(b, te->y);
			check_atomic_cfg_edge(cfg, b->curr, join);
			b->curr = cfg->nodes[join].has_in ? join : -1;
		}
	case_end;

	case_ast_node(te, TernaryWhenExpr, node);
		if (te->cond != nullptr && te->cond->tav.value().kind == ExactValue_Bool) {
			if (te->cond->tav.value().value_bool) {
				check_atomic_cfg_build(b, te->x);
			} else {
				check_atomic_cfg_build(b, te->y);
			}
		}
	case_end;

	case_ast_node(oe, OrElseExpr, node);
		check_atomic_cfg_build(b, oe->x);
		if (b->curr >= 0) {
			i32 after_x = b->curr;
			i32 join = check_atomic_cfg_node(cfg);
			check_atomic_cfg_edge(cfg, after_x, join);
			check_atomic_cfg_build(b, oe->y);
			check_atomic_cfg_edge(cfg, b->curr, join);
			b->curr = cfg->nodes[join].has_in ? join : -1;
		}
	case_end;

	case_ast_node(re, OrReturnExpr, node);
		check_atomic_cfg_build(b, re->expr);
	case_end;

	case_ast_node(be, OrBranchExpr, node);
		check_atomic_cfg_build(b, be->expr);
		if (b->curr >= 0) {
			bool is_cont = (be->token.kind == Token_or_continue);
			i32 tgt = check_atomic_cfg_find_target(b, be->label, is_cont);
			check_atomic_cfg_edge(cfg, b->curr, tgt);
		}
	case_end;

	case_ast_node(ta, TypeAssertion, node);
		check_atomic_cfg_build(b, ta->expr);
	case_end;

	case_ast_node(tc, TypeCast, node);
		check_atomic_cfg_build(b, tc->expr);
	case_end;

	case_ast_node(ac, AutoCast, node);
		check_atomic_cfg_build(b, ac->expr);
	case_end;

	case_ast_node(te, TagExpr, node);
		check_atomic_cfg_build(b, te->expr);
	case_end;

	case_ast_node(es, ExprStmt, node);
		check_atomic_cfg_build(b, es->expr);
	case_end;

	case_ast_node(vd, ValueDecl, node);
		if (vd->is_mutable) {
			for (Ast *value : vd->values) {
				check_atomic_cfg_build(b, value);
			}
		}
	case_end;

	case_ast_node(as, AssignStmt, node);
		for (Ast *rhs : as->rhs) {
			check_atomic_cfg_build(b, rhs);
		}
		for (Ast *lhs : as->lhs) {
			check_atomic_cfg_build(b, lhs);
		}
	case_end;

	case_ast_node(us, UsingStmt, node);
		for (Ast *expr : us->list) {
			check_atomic_cfg_build(b, expr);
		}
	case_end;

	case_ast_node(ds, DeferStmt, node);
		// Deferred calls are excluded from the main CFG.
	case_end;

	case_ast_node(rs, ReturnStmt, node);
		for (Ast *result : rs->results) {
			check_atomic_cfg_build(b, result);
		}
		b->curr = -1;
	case_end;

	case_ast_node(bs, BranchStmt, node);
		switch (bs->token.kind) {
		case Token_break:
			check_atomic_cfg_edge(cfg, b->curr, check_atomic_cfg_find_target(b, bs->label, false));
			b->curr = -1;
			break;
		case Token_continue:
			check_atomic_cfg_edge(cfg, b->curr, check_atomic_cfg_find_target(b, bs->label, true));
			b->curr = -1;
			break;
		case Token_fallthrough:
			check_atomic_cfg_edge(cfg, b->curr, b->fallthrough);
			b->curr = -1;
			break;
		}
	case_end;

	case_ast_node(bs, BlockStmt, node);
		if (bs->label != nullptr) {
			i32 after = check_atomic_cfg_node(cfg);
			array_add(&b->targets, AtomicCFGTarget{check_atomic_label_name(bs->label), after, -1, false});
			for (Ast *stmt : bs->stmts) {
				check_atomic_cfg_build(b, stmt);
			}
			check_atomic_cfg_edge(cfg, b->curr, after);
			array_pop(&b->targets);
			b->curr = cfg->nodes[after].has_in ? after : -1;
		} else {
			for (Ast *stmt : bs->stmts) {
				check_atomic_cfg_build(b, stmt);
			}
		}
	case_end;

	case_ast_node(is, IfStmt, node);
		i32 after = check_atomic_cfg_node(cfg);
		if (is->label != nullptr) {
			array_add(&b->targets, AtomicCFGTarget{check_atomic_label_name(is->label), after, -1, false});
		}
		check_atomic_cfg_build(b, is->init);
		check_atomic_cfg_build(b, is->cond);
		if (b->curr >= 0) {
			i32 br = b->curr;
			b->curr = br;
			check_atomic_cfg_build(b, is->body);
			check_atomic_cfg_edge(cfg, b->curr, after);
			if (is->else_stmt != nullptr) {
				b->curr = br;
				check_atomic_cfg_build(b, is->else_stmt);
				check_atomic_cfg_edge(cfg, b->curr, after);
			} else {
				check_atomic_cfg_edge(cfg, br, after);
			}
		}
		if (is->label != nullptr) {
			array_pop(&b->targets);
		}
		b->curr = cfg->nodes[after].has_in ? after : -1;
	case_end;

	case_ast_node(ws, WithStmt, node);
		i32 after = check_atomic_cfg_node(cfg);
		if (ws->label != nullptr) {
			array_add(&b->targets, AtomicCFGTarget{check_atomic_label_name(ws->label), after, -1, false});
		}
		check_atomic_cfg_build(b, ws->opener);
		check_atomic_cfg_build(b, ws->body);
		check_atomic_cfg_edge(cfg, b->curr, after);
		if (ws->label != nullptr) {
			array_pop(&b->targets);
		}
		b->curr = cfg->nodes[after].has_in ? after : -1;
	case_end;

	case_ast_node(ws, WhenStmt, node);
		if (ws->is_cond_determined) {
			if (ws->determined_cond) {
				check_atomic_cfg_build(b, ws->body);
			} else {
				check_atomic_cfg_build(b, ws->else_stmt);
			}
		}
	case_end;

	case_ast_node(fs, ForStmt, node);
		check_atomic_cfg_build(b, fs->init);
		if (b->curr < 0) {
			break;
		}
		i32 header = check_atomic_cfg_node(cfg);
		i32 post   = check_atomic_cfg_node(cfg);
		i32 after  = check_atomic_cfg_node(cfg);
		check_atomic_cfg_edge(cfg, b->curr, header);
		b->curr = header;
		check_atomic_cfg_build(b, fs->cond);
		if (b->curr >= 0) {
			bool always_true = fs->cond == nullptr ||
			                   (fs->cond->tav.mode == Addressing_Constant &&
			                    fs->cond->tav.value().kind == ExactValue_Bool &&
			                    fs->cond->tav.value().value_bool);
			if (!always_true) {
				check_atomic_cfg_edge(cfg, b->curr, after);
			}
		}
		i32 prev_ft = b->fallthrough;
		b->fallthrough = -1;
		array_add(&b->targets, AtomicCFGTarget{check_atomic_label_name(fs->label), after, post, true});
		check_atomic_cfg_build(b, fs->body);
		check_atomic_cfg_edge(cfg, b->curr, post);
		array_pop(&b->targets);
		b->fallthrough = prev_ft;
		if (cfg->nodes[post].has_in) {
			b->curr = post;
			check_atomic_cfg_build(b, fs->post);
			check_atomic_cfg_edge(cfg, b->curr, header);
		}
		b->curr = cfg->nodes[after].has_in ? after : -1;
	case_end;

	case_ast_node(rs, RangeStmt, node);
		check_atomic_cfg_build(b, rs->init);
		check_atomic_cfg_build(b, rs->expr);
		if (b->curr < 0) {
			break;
		}
		i32 header = check_atomic_cfg_node(cfg);
		i32 after  = check_atomic_cfg_node(cfg);
		check_atomic_cfg_edge(cfg, b->curr, header);
		check_atomic_cfg_edge(cfg, header, after);
		i32 prev_ft = b->fallthrough;
		b->fallthrough = -1;
		array_add(&b->targets, AtomicCFGTarget{check_atomic_label_name(rs->label), after, header, true});
		b->curr = header;
		check_atomic_cfg_build(b, rs->body);
		check_atomic_cfg_edge(cfg, b->curr, header);
		array_pop(&b->targets);
		b->fallthrough = prev_ft;
		b->curr = cfg->nodes[after].has_in ? after : -1;
	case_end;

	case_ast_node(ss, SwitchStmt, node);
		check_atomic_cfg_build(b, ss->init);
		check_atomic_cfg_build(b, ss->tag);
		if (b->curr < 0) {
			break;
		}
		check_atomic_cfg_build_switch(b, ss->label, ss->body);
	case_end;

	case_ast_node(ss, TypeSwitchStmt, node);
		if (ss->tag != nullptr) {
			if (ss->tag->kind == Ast_AssignStmt) {
				for (Ast *rhs : ss->tag->AssignStmt.rhs) {
					check_atomic_cfg_build(b, rhs);
				}
			} else {
				check_atomic_cfg_build(b, ss->tag);
			}
		}
		if (b->curr < 0) {
			break;
		}
		check_atomic_cfg_build_switch(b, ss->label, ss->body);
	case_end;
	}
}

gb_internal AtomicCFG *check_atomic_cfg(AtomicProcedure *p) {
	if (!p->cfg_built) {
		p->cfg_built = true;
		p->cfg.nodes = array_make<AtomicCFGNode>(temporary_allocator(), 0, 16);
		if (p->decl != nullptr && p->decl->proc != nullptr && p->decl->proc->proc_info != nullptr && p->decl->proc->proc_info->body != nullptr) {
			i32 entry = check_atomic_cfg_node(&p->cfg, nullptr);
			p->cfg.nodes[entry].has_in = true;
			AtomicCFGBuilder b = {
				&p->cfg,
				entry,
				-1,
				array_make<AtomicCFGTarget>(temporary_allocator(), 0, 8),
			};
			check_atomic_cfg_build(&b, p->decl->proc->proc_info->body);
		}
	}
	return &p->cfg;
}

gb_internal bool check_atomic_has_seq_cst_fence(AtomicProcedure const &p) {
	for (Ast *fence : p.acquires) {
		if (check_atomic_order_of(fence->CallExpr.args[0]) == OdinAtomicMemoryOrder_seq_cst) {
			return true;
		}
	}
	return false;
}

gb_internal bool check_atomic_call_is_seq_cst_fence(PtrMap<DeclInfo *, AtomicProcedure> *procedures, AtomicProcedure *p, Ast *call) {
	if (call == nullptr) {
		return false;
	}
	for (Ast *fence : p->acquires) {
		if (fence == call && check_atomic_order_of(fence->CallExpr.args[0]) == OdinAtomicMemoryOrder_seq_cst) {
			return true;
		}
	}
	Entity *e = entity_of_node(call->CallExpr.proc);
	if (e == nullptr || e->kind != Entity_Procedure || e->decl_info == nullptr) {
		return false;
	}
	PtrSet<DeclInfo *> reached = {};
	check_atomic_cover(&reached, e->decl_info);
	bool fenced = false;
	for (auto const &entry : *procedures) {
		fenced |= check_atomic_has_seq_cst_fence(entry.value) && ptr_set_exists(&reached, entry.key);
	}
	ptr_set_destroy(&reached);
	return fenced;
}

gb_internal bool check_atomic_cfg_reaches(
    AtomicCFG *cfg,
    PtrMap<Ast *, Entity *> *rmw_barriers,
    i32 from,
    i32 to,
    Entity *blocked_barrier,
    Array<i32> *out_path=nullptr,
    PtrMap<DeclInfo *, AtomicProcedure> *seq_cst_procedures=nullptr,
    AtomicProcedure *seq_cst_proc=nullptr) {
	isize n = cfg->nodes.count;
	if (from < 0 || to < 0 || from >= n || to >= n) {
		return false;
	}
	Array<bool> visited = array_make<bool>(temporary_allocator(), n, n);
	for (isize i = 0; i < n; i++) {
		visited[i] = false;
	}
	Array<i32> parent = {};
	if (out_path != nullptr) {
		parent = array_make<i32>(temporary_allocator(), n, n);
		for (isize i = 0; i < n; i++) {
			parent[i] = -1;
		}
	}
	Array<i32> queue = array_make<i32>(temporary_allocator(), 0, 16);
	array_add(&queue, from);
	visited[from] = true;

	for (isize qh = 0; qh < queue.count; qh++) {
		i32 u = queue[qh];
		if (u != from && u != to && cfg->nodes[u].call != nullptr) {
			if (blocked_barrier != nullptr && check_atomic_barrier_location(rmw_barriers, cfg->nodes[u].call) == blocked_barrier) {
				continue;
			}
			if (seq_cst_procedures != nullptr && seq_cst_proc != nullptr && check_atomic_call_is_seq_cst_fence(seq_cst_procedures, seq_cst_proc, cfg->nodes[u].call)) {
				continue;
			}
		}
		for (i32 v : cfg->nodes[u].succs) {
			if (v == to) {
				if (out_path != nullptr) {
					i32 cur = u;
					while (cur >= 0 && cur != from) {
						array_add(out_path, cur);
						cur = parent[cur];
					}
				}
				return true;
			}
			if (!visited[v]) {
				visited[v] = true;
				if (out_path != nullptr) {
					parent[v] = u;
				}
				array_add(&queue, v);
			}
		}
	}
	return false;
}

gb_internal bool check_atomic_cfg_may_reach(AtomicProcedure *p, Ast *from_call, Ast *to_call) {
	AtomicCFG *cfg = check_atomic_cfg(p);
	i32 *from = map_get(&cfg->call_node, from_call);
	i32 *to   = map_get(&cfg->call_node, to_call);
	if (from == nullptr || to == nullptr) {
		return true;
	}
	return check_atomic_cfg_reaches(cfg, nullptr, *from, *to, nullptr, nullptr);
}

gb_internal bool check_atomic_has_dominating_barrier(AtomicProcedure *p, PtrMap<Ast *, Entity *> *rmw_barriers, AtomicStoreLoad const &sl, Entity *barrier_loc) {
	AtomicCFG *cfg = check_atomic_cfg(p);
	i32 *from = map_get(&cfg->call_node, sl.store->call);
	i32 *to   = map_get(&cfg->call_node, sl.load->call);
	if (from == nullptr || to == nullptr) {
		return false;
	}
	return !check_atomic_cfg_reaches(cfg, rmw_barriers, *from, *to, barrier_loc, nullptr);
}

gb_internal bool check_atomic_seq_cst_ordered(PtrMap<DeclInfo *, AtomicProcedure> *procedures, AtomicStoreLoad const &sl) {
	if (sl.store->seq_cst && sl.load->seq_cst) {
		return true;
	}
	AtomicProcedure *p = check_atomic_procedure(procedures, sl.store->decl);
	AtomicCFG *cfg = check_atomic_cfg(p);
	i32 *from = map_get(&cfg->call_node, sl.store->call);
	i32 *to   = map_get(&cfg->call_node, sl.load->call);
	if (from == nullptr || to == nullptr) {
		return false;
	}
	return !check_atomic_cfg_reaches(cfg, nullptr, *from, *to, nullptr, nullptr, procedures, p);
}

gb_internal bool check_atomic_pair_mutually_ordered(PtrMap<DeclInfo *, AtomicProcedure> *procedures, PtrMap<Ast *, Entity *> *rmw_barriers, AtomicStoreLoad const &x, AtomicStoreLoad const &y) {
	AtomicProcedure *px = check_atomic_procedure(procedures, x.store->decl);
	AtomicProcedure *py = check_atomic_procedure(procedures, y.store->decl);
	AtomicCFG *cfg_x = check_atomic_cfg(px);
	i32 *x_from = map_get(&cfg_x->call_node, x.store->call);
	i32 *x_to   = map_get(&cfg_x->call_node, x.load->call);
	if (x_from == nullptr || x_to == nullptr) {
		return false;
	}
	Array<i32> path = array_make<i32>(temporary_allocator(), 0, 16);
	if (!check_atomic_cfg_reaches(cfg_x, rmw_barriers, *x_from, *x_to, nullptr, &path)) {
		return true;
	}
	Array<Entity *> candidates = array_make<Entity *>(temporary_allocator(), 0, 8);
	for (i32 u : path) {
		Ast *call = cfg_x->nodes[u].call;
		if (call == nullptr) {
			continue;
		}
		Entity *bloc = check_atomic_barrier_location(rmw_barriers, call);
		if (bloc == nullptr) {
			continue;
		}
		bool seen = false;
		for (Entity *existing : candidates) {
			if (existing == bloc) {
				seen = true;
				break;
			}
		}
		if (!seen) {
			array_add(&candidates, bloc);
		}
	}
	for (Entity *bloc : candidates) {
		if (!check_atomic_cfg_reaches(cfg_x, rmw_barriers, *x_from, *x_to, bloc, nullptr) &&
		    check_atomic_has_dominating_barrier(py, rmw_barriers, y, bloc)) {
			return true;
		}
	}
	return false;
}

gb_internal int check_atomic_access_key_cmp(AtomicAccess const *a, AtomicAccess const *b) {
	uintptr xa = cast(uintptr)a->location;
	uintptr xb = cast(uintptr)b->location;
	if (xa != xb) {
		return xa < xb ? -1 : +1;
	}
	if (a->index != b->index) {
		return a->index < b->index ? -1 : +1;
	}
	return 0;
}

gb_internal int check_atomic_access_cmp(void const *a, void const *b) {
	AtomicAccess const *x = cast(AtomicAccess const *)a;
	AtomicAccess const *y = cast(AtomicAccess const *)b;
	if (x->decl != y->decl) {
		if (cast(uintptr)x->decl < cast(uintptr)y->decl) {
			return -1;
		}
		return +1;
	}
	return token_pos_cmp(ast_token(x->call).pos, ast_token(y->call).pos);
}

gb_internal int check_atomic_store_load_cmp(void const *a, void const *b) {
	AtomicStoreLoad const *x = cast(AtomicStoreLoad const *)a;
	AtomicStoreLoad const *y = cast(AtomicStoreLoad const *)b;
	int sc = check_atomic_access_key_cmp(x->store, y->store);
	if (sc != 0) {
		return sc;
	}
	return check_atomic_access_key_cmp(x->load, y->load);
}

gb_internal int check_atomic_report_cmp(void const *a, void const *b) {
	AtomicReport const *x = cast(AtomicReport const *)a;
	AtomicReport const *y = cast(AtomicReport const *)b;
	i32 cmp = token_pos_cmp(ast_token(x->site).pos, ast_token(y->site).pos);
	if (cmp != 0) {
		return cmp;
	}
	return cast(int)x->kind - cast(int)y->kind;
}

gb_internal void check_atomic_flush_defers(AtomicScan *s, isize base, TokenPos end_pos) {
	for (isize i = base; i < s->scope_defers.count; i++) {
		AtomicSync rel = s->scope_defers[i];
		rel.pos        = end_pos;
		rel.arms       = slice_from_array(array_clone(temporary_allocator(), s->arms));
		rel.deferred   = false;
		rel.scope_exit = true;
		array_add(&s->syncs, rel);
	}
	s->scope_defers.count = base;
}

gb_internal void check_atomic_add_syncs(AtomicScan *s, Ast *call, Entity *callee, Entity *proc, bool deferred) {
	AtomicSync sync = {};
	sync.call     = call;
	sync.pos      = ast_token(call).pos;
	sync.deferred = deferred;
	if (entity_procedure_cold(proc)->synchronizes != OdinAtomicMemoryOrder_relaxed) {
		sync.arms   = slice_from_array(array_clone(temporary_allocator(), s->arms));
		sync.order  = cast(OdinAtomicMemoryOrder)entity_procedure_cold(proc)->synchronizes;
		sync.shared = entity_procedure_cold(proc)->synchronizes_shared;
		if (Ast *arg = check_atomic_call_argument(call, callee, 0)) {
			sync.object = check_atomic_object(arg);
		}
		array_add(&s->syncs, sync);
		if (deferred && check_atomic_order_releases(sync.order)) {
			array_add(&s->scope_defers, sync);
		}
		return;
	}
	if (proc->decl_info == nullptr) {
		return;
	}
	if (s->inferring != nullptr && ptr_set_exists(s->inferring, proc->decl_info)) {
		check_atomic_infer(s->inferring, proc->decl_info);
	}
	Slice<AtomicEffect> *effects = map_get(&atomic_effects, proc->decl_info);
	if (effects == nullptr) {
		return;
	}
	for (AtomicEffect const &effect : *effects) {
		sync.arms   = slice_from_array(array_clone(temporary_allocator(), s->arms));
		sync.order  = effect.order;
		sync.shared = effect.shared;
		sync.object = effect.object;
		if (effect.param >= 0) {
			sync.object = {};
			if (Ast *arg = check_atomic_call_argument(call, callee, effect.param)) {
				AtomicObject o = check_atomic_object(arg);
				if (o.root != nullptr) {
					sync.object = AtomicObject{o.root, concatenate_strings(temporary_allocator(), o.path, effect.object.path)};
				}
			}
		}
		array_add(&s->syncs, sync);
		if (deferred && check_atomic_order_releases(sync.order)) {
			array_add(&s->scope_defers, sync);
		}
	}
}

// the plain reads within a statement or an expression, of which only the address is used when `addr`
gb_internal void check_atomic_scan(AtomicScan *s, Ast *node, bool addr) {
	if (node == nullptr || node->tav.mode == Addressing_Constant || node->tav.mode == Addressing_Type) {
		return;
	}
	AtomicPlace place = s->place;
	switch (node->kind) {
	case Ast_Ident:
	case Ast_SelectorExpr:
	case Ast_IndexExpr:
		if (!addr) {
			Entity *e = check_atomic_location(node);
			if (e != nullptr) {
				if (map_get(&atomic_uses, e) != nullptr) {
					array_add(&s->reads, AtomicAt{node, slice_from_array(array_clone(temporary_allocator(), s->arms))});
				}
				if (s->check_guarded && e->kind == Entity_Variable && entity_variable_cold(e)->guarded_by != nullptr) {
					array_add(&s->guarded_reads, AtomicAt{node, slice_from_array(array_clone(temporary_allocator(), s->arms))});
				}
			}
		}
		break;
	case Ast_CallExpr:
		if (s->places != nullptr) {
			AtomicPlace call_place = s->place;
			call_place.arms = slice_from_array(array_clone(temporary_allocator(), s->arms));
			map_set(s->places, node, call_place);
		}
		break;
	case Ast_ForStmt:
	case Ast_RangeStmt:
		if (s->place.loop == nullptr) {
			s->place.loop = node;
		}
		break;
	case Ast_DeferStmt:
		s->place.deferred = true;
		break;
	}

	switch (node->kind) {
	case_ast_node(pe, ParenExpr, node);
		check_atomic_scan(s, pe->expr, addr);
	case_end;

	case_ast_node(ue, UnaryExpr, node);
		if (ue->op.kind == Token_And) {
			check_atomic_address_taken(s, ue->expr);
		}
		check_atomic_scan(s, ue->expr, ue->op.kind == Token_And);
	case_end;

	case_ast_node(be, BinaryExpr, node);
		check_atomic_scan(s, be->left,  false);
		check_atomic_scan(s, be->right, false);
	case_end;

	case_ast_node(se, SelectorExpr, node);
		Entity *pkg = entity_of_node(se->expr);
		if (pkg != nullptr && pkg->kind == Entity_ImportName) {
			break;
		}
		// reading a field reads only it, of what it is within
		if (is_type_pointer(se->expr->tav.type)) {
			check_atomic_scan(s, se->expr, false);
		} else {
			check_atomic_scan(s, se->expr, addr || se->swizzle_count == 0);
		}
	case_end;

	case_ast_node(ie, IndexExpr, node);
		Type *t = base_type(ie->expr->tav.type);
		if (t != nullptr && (t->kind == Type_Array || t->kind == Type_EnumeratedArray || t->kind == Type_FixedCapacityDynamicArray || t->kind == Type_Matrix || t->kind == Type_Struct)) {
			check_atomic_scan(s, ie->expr, true);
		} else {
			check_atomic_scan(s, ie->expr, false);
		}
		check_atomic_scan(s, ie->index, false);
	case_end;

	case_ast_node(mie, MatrixIndexExpr, node);
		check_atomic_scan(s, mie->expr, true);
		check_atomic_scan(s, mie->row_index, false);
		check_atomic_scan(s, mie->column_index, false);
	case_end;

	case_ast_node(de, DerefExpr, node);
		check_atomic_scan(s, de->expr, false);
	case_end;

	case_ast_node(se, SliceExpr, node);
		if (is_type_array_like(se->expr->tav.type)) {
			check_atomic_address_taken(s, se->expr);
		}
		check_atomic_scan(s, se->expr, is_type_array_like(se->expr->tav.type));
		check_atomic_scan(s, se->low,  false);
		check_atomic_scan(s, se->high, false);
	case_end;

	case_ast_node(ce, CallExpr, node);
		Ast *proc = unparen_expr(ce->proc);
		if (proc->tav.mode != Addressing_Type && proc->tav.mode != Addressing_Builtin) {
			Entity *e = nullptr;
			if (proc->kind == Ast_Ident || proc->kind == Ast_SelectorExpr) {
				e = entity_of_node(proc);
			}
			if (e != nullptr && e->kind == Entity_Procedure) {
				check_atomic_add_syncs(s, node, e, e, s->place.deferred);

				DeferredProcedure dp = entity_procedure_cold(e)->deferred_procedure;
				switch (dp.kind) {
				case DeferredProcedure_in:
				case DeferredProcedure_in_out:
				case DeferredProcedure_in_by_ptr:
				case DeferredProcedure_in_out_by_ptr:
					if (dp.entity != nullptr && dp.entity->kind == Entity_Procedure) {
						check_atomic_add_syncs(s, node, e, dp.entity, true);
					}
					break;
				}
			}
			check_atomic_scan(s, proc, false);
		}
		for (Ast *arg : ce->args) {
			check_atomic_scan(s, arg, false);
		}
	case_end;

	case_ast_node(sce, SelectorCallExpr, node);
		check_atomic_scan(s, sce->call, false);
	case_end;

	case_ast_node(el, Ellipsis, node);
		check_atomic_scan(s, el->expr, false);
	case_end;

	case_ast_node(cl, CompoundLit, node);
		for (Ast *elem : cl->elems) {
			check_atomic_scan(s, elem, false);
		}
	case_end;

	case_ast_node(fv, FieldValue, node);
		check_atomic_scan(s, fv->value, false);
	case_end;

	case_ast_node(te, TernaryIfExpr, node);
		check_atomic_scan(s, te->cond, false);
		check_atomic_scan_arm(s, node, 0, te->x);
		check_atomic_scan_arm(s, node, 1, te->y);
	case_end;

	case_ast_node(te, TernaryWhenExpr, node);
		if (te->cond != nullptr && te->cond->tav.value().kind == ExactValue_Bool) {
			if (te->cond->tav.value().value_bool) {
				check_atomic_scan(s, te->x, false);
			} else {
				check_atomic_scan(s, te->y, false);
			}
		}
	case_end;

	case_ast_node(oe, OrElseExpr, node);
		check_atomic_scan(s, oe->x, false);
		check_atomic_scan(s, oe->y, false);
	case_end;

	case_ast_node(re, OrReturnExpr, node);
		check_atomic_scan(s, re->expr, false);
		if (s->exits != nullptr) {
			array_add(s->exits, AtomicExit{s->syncs.count, slice_from_array(array_clone(temporary_allocator(), s->arms))});
		}
	case_end;

	case_ast_node(be, OrBranchExpr, node);
		check_atomic_scan(s, be->expr, false);
	case_end;

	case_ast_node(ta, TypeAssertion, node);
		check_atomic_scan(s, ta->expr, false);
	case_end;

	case_ast_node(tc, TypeCast, node);
		check_atomic_scan(s, tc->expr, false);
	case_end;

	case_ast_node(ac, AutoCast, node);
		check_atomic_scan(s, ac->expr, false);
	case_end;

	case_ast_node(te, TagExpr, node);
		check_atomic_scan(s, te->expr, false);
	case_end;

	case_ast_node(es, ExprStmt, node);
		check_atomic_scan(s, es->expr, false);
		check_atomic_discard(s, es->expr);
	case_end;

	case_ast_node(vd, ValueDecl, node);
		if (vd->is_mutable) {
			for (Ast *value : vd->values) {
				check_atomic_scan(s, value, false);
			}
			if (vd->values.count == 1 && vd->names.count == 2 && is_blank_ident(vd->names[1])) {
				check_atomic_discard(s, vd->values[0]);
			}
		}
	case_end;

	case_ast_node(as, AssignStmt, node);
		for (Ast *rhs : as->rhs) {
			check_atomic_scan(s, rhs, false);
		}
		for (Ast *lhs : as->lhs) {
			check_atomic_scan(s, lhs, as->op.kind == Token_Eq);
			Entity *e = check_atomic_location(lhs);
			if (e != nullptr) {
				if (as->op.kind == Token_Eq && map_get(&atomic_uses, e) != nullptr) {
					array_add(&s->writes, AtomicAt{lhs, slice_from_array(array_clone(temporary_allocator(), s->arms))});
				}
				if (s->check_guarded && e->kind == Entity_Variable && entity_variable_cold(e)->guarded_by != nullptr) {
					array_add(&s->guarded_writes, AtomicAt{lhs, slice_from_array(array_clone(temporary_allocator(), s->arms))});
				}
			}
		}
		if (as->op.kind == Token_Eq && as->rhs.count == 1 && as->lhs.count == 2 && is_blank_ident(as->lhs[1])) {
			check_atomic_discard(s, as->rhs[0]);
		}
	case_end;

	case_ast_node(bs, BlockStmt, node);
		isize defer_base = s->scope_defers.count;
		for (Ast *stmt : bs->stmts) {
			check_atomic_scan(s, stmt, false);
		}
		check_atomic_flush_defers(s, defer_base, ast_end_token(node).pos);
	case_end;

	case_ast_node(is, IfStmt, node);
		isize defer_base = s->scope_defers.count;
		check_atomic_scan(s, is->init, false);
		check_atomic_scan(s, is->cond, false);
		check_atomic_scan_arm(s, node, 0, is->body);
		check_atomic_scan_arm(s, node, 1, is->else_stmt);
		check_atomic_flush_defers(s, defer_base, ast_end_token(node).pos);
	case_end;

	case_ast_node(ws, WithStmt, node);
		if (ws->body != nullptr) {
			isize defer_base = s->scope_defers.count;
			check_atomic_scan(s, ws->opener, false);
			check_atomic_scan(s, ws->body, false);
			check_atomic_flush_defers(s, defer_base, ast_end_token(ws->body).pos);
		} else {
			check_atomic_scan(s, ws->opener, false);
		}
	case_end;

	case_ast_node(ws, WhenStmt, node);
		if (ws->is_cond_determined) {
			if (ws->determined_cond) {
				check_atomic_scan(s, ws->body, false);
			} else {
				check_atomic_scan(s, ws->else_stmt, false);
			}
		}
	case_end;

	case_ast_node(rs, ReturnStmt, node);
		for (Ast *result : rs->results) {
			check_atomic_scan(s, result, false);
		}
		if (s->exits != nullptr) {
			array_add(s->exits, AtomicExit{s->syncs.count, slice_from_array(array_clone(temporary_allocator(), s->arms))});
		}
	case_end;

	case_ast_node(fs, ForStmt, node);
		isize defer_base = s->scope_defers.count;
		check_atomic_scan(s, fs->init, false);
		check_atomic_scan(s, fs->cond, false);
		check_atomic_scan(s, fs->post, false);
		check_atomic_scan(s, fs->body, false);
		check_atomic_flush_defers(s, defer_base, ast_end_token(node).pos);
	case_end;

	case_ast_node(rs, RangeStmt, node);
		isize defer_base = s->scope_defers.count;
		bool by_ref = false;
		for (Ast *val : rs->vals) {
			by_ref |= val->kind == Ast_UnaryExpr && val->UnaryExpr.op.kind == Token_And;
		}
		if (by_ref && is_type_array_like(rs->expr->tav.type)) {
			check_atomic_address_taken(s, rs->expr);
		}
		check_atomic_scan(s, rs->init, false);
		check_atomic_scan(s, rs->expr, by_ref && is_type_array_like(rs->expr->tav.type));
		check_atomic_scan(s, rs->body, false);
		check_atomic_flush_defers(s, defer_base, ast_end_token(node).pos);
	case_end;

	case_ast_node(ss, SwitchStmt, node);
		isize defer_base = s->scope_defers.count;
		check_atomic_scan(s, ss->init, false);
		check_atomic_scan(s, ss->tag, false);
		check_atomic_scan_clauses(s, node, ss->body);
		check_atomic_flush_defers(s, defer_base, ast_end_token(node).pos);
	case_end;

	case_ast_node(ss, TypeSwitchStmt, node);
		isize defer_base = s->scope_defers.count;
		if (ss->tag != nullptr && ss->tag->kind == Ast_AssignStmt) {
			for (Ast *rhs : ss->tag->AssignStmt.rhs) {
				check_atomic_scan(s, rhs, false);
			}
		}
		check_atomic_scan_clauses(s, node, ss->body);
		check_atomic_flush_defers(s, defer_base, ast_end_token(node).pos);
	case_end;

	case_ast_node(cc, CaseClause, node);
		for (Ast *expr : cc->list) {
			check_atomic_scan(s, expr, false);
		}
		for (Ast *stmt : cc->stmts) {
			check_atomic_scan(s, stmt, false);
		}
	case_end;

	case_ast_node(ds, DeferStmt, node);
		check_atomic_scan(s, ds->stmt, false);
	case_end;
	}
	s->place = place;
}

gb_internal void check_atomic_scan_arm(AtomicScan *s, Ast *branch, i32 arm, Ast *node) {
	array_add(&s->arms, AtomicArm{branch, arm});
	check_atomic_scan(s, node, false);
	array_pop(&s->arms);
}

gb_internal void check_atomic_scan_clauses(AtomicScan *s, Ast *node, Ast *body) {
	if (body == nullptr || body->kind != Ast_BlockStmt) {
		check_atomic_scan(s, body, false);
		return;
	}
	Slice<Ast *> const &clauses = body->BlockStmt.stmts;
	bool falls = false;
	for (Ast *clause : clauses) {
		if (clause->kind != Ast_CaseClause || clause->CaseClause.stmts.count == 0) {
			continue;
		}
		Ast *last = clause->CaseClause.stmts[clause->CaseClause.stmts.count-1];
		falls |= last->kind == Ast_BranchStmt && last->BranchStmt.token.kind == Token_fallthrough;
	}
	for_array(i, clauses) {
		if (falls) {
			check_atomic_scan(s, clauses[i], false);
		} else {
			check_atomic_scan_arm(s, node, cast(i32)i, clauses[i]);
		}
	}
}

gb_internal bool check_atomic_encloses(Slice<AtomicArm> const &outer, Slice<AtomicArm> const &inner) {
	if (outer.count > inner.count) {
		return false;
	}
	for_array(i, outer) {
		if (outer[i].branch != inner[i].branch || outer[i].arm != inner[i].arm) {
			return false;
		}
	}
	return true;
}

gb_internal bool check_atomic_synchronized(Array<AtomicSync> const &syncs, AtomicAt const &access, bool write) {
	TokenPos pos = ast_token(access.node).pos;
	for (AtomicSync const &a : syncs) {
		if (a.deferred || a.scope_exit || (write && a.shared) || !check_atomic_encloses(a.arms, access.arms)) {
			continue;
		}
		TokenPos at = a.pos;
		bool undone = false;
		if (token_pos_cmp(at, pos) < 0 && check_atomic_order_acquires(a.order)) {
			// unlocked since
			for (AtomicSync const &r : syncs) {
				TokenPos rt = r.pos;
				undone |= !r.deferred && check_atomic_encloses(r.arms, access.arms) &&
				          token_pos_cmp(at, rt) < 0 && token_pos_cmp(rt, pos) < 0 &&
				          check_atomic_order_releases(r.order) && check_atomic_may_be_same_object(a.object, r.object);
			}
		} else if (write && token_pos_cmp(pos, at) < 0 && check_atomic_order_releases(a.order)) {
			// the unlock of a lock taken since
			for (AtomicSync const &l : syncs) {
				TokenPos lt = l.pos;
				undone |= !l.deferred && !l.scope_exit && token_pos_cmp(pos, lt) < 0 && token_pos_cmp(lt, at) < 0 &&
				          check_atomic_order_acquires(l.order) && check_atomic_may_be_same_object(a.object, l.object);
			}
		} else {
			continue;
		}
		if (!undone) {
			return true;
		}
	}
	return false;
}

gb_internal void check_atomic_infer(PtrSet<DeclInfo *> *inferring, DeclInfo *decl) {
	Entity *pe = decl->entity;
	if (map_get(&atomic_effects, decl) != nullptr || decl->proc->proc_info == nullptr || decl->proc->proc_info->body == nullptr ||
	    (pe != nullptr && pe->kind == Entity_Procedure && entity_procedure_cold(pe)->synchronizes != OdinAtomicMemoryOrder_relaxed)) {
		return;
	}
	// nothing, while within itself
	map_set(&atomic_effects, decl, Slice<AtomicEffect>{});

	ProcInfo *pi = decl->proc->proc_info;
	auto exits = array_make<AtomicExit>(temporary_allocator(), 0, 0);
	AtomicScan s = {};
	s.reads     = array_make<AtomicAt>  (temporary_allocator(), 0, 0);
	s.writes    = array_make<AtomicAt>  (temporary_allocator(), 0, 0);
	s.syncs     = array_make<AtomicSync>(temporary_allocator(), 0, 0);
	s.scope_defers = array_make<AtomicSync>(temporary_allocator(), 0, 0);
	s.arms      = array_make<AtomicArm> (temporary_allocator(), 0, 0);
	s.exits     = &exits;
	s.inferring = inferring;
	check_atomic_scan(&s, pi->body, false);
	Slice<Ast *> const &stmts = pi->body->BlockStmt.stmts;
	if (stmts.count == 0 || stmts[stmts.count-1]->kind != Ast_ReturnStmt) {
		array_add(&exits, AtomicExit{s.syncs.count, {}});
	}

	Type *pt = base_type(pi->type);
	auto effects = array_make<AtomicEffect>(temporary_allocator(), 0, 0);
	for_array(i, s.syncs) {
		if (s.syncs[i].scope_exit) {
			continue;
		}
		AtomicObject const &object = s.syncs[i].object;
		bool seen = false;
		for (isize j = 0; j < i; j++) {
			if (s.syncs[j].scope_exit) {
				continue;
			}
			seen |= check_atomic_same_object(s.syncs[j].object, object);
		}
		if (seen) {
			continue;
		}

		AtomicEffect effect = {-1, object, OdinAtomicMemoryOrder_relaxed, true};
		bool releases = false;
		bool acquired = false;
		for (isize j = i; j < s.syncs.count; j++) {
			AtomicSync const &r = s.syncs[j];
			if (r.scope_exit || !check_atomic_same_object(r.object, object)) {
				continue;
			}
			if (!acquired && check_atomic_order_releases(r.order)) {
				releases = true;
				effect.shared &= r.shared;
			}
			acquired |= !r.deferred && check_atomic_order_acquires(r.order);
		}
		bool acquires = false;
		for (AtomicExit const &exit : exits) {
			for (isize j = 0; j < exit.syncs; j++) {
				AtomicSync const &a = s.syncs[j];
				if (a.deferred || a.scope_exit || !check_atomic_order_acquires(a.order) || !check_atomic_same_object(a.object, object) || !check_atomic_encloses(a.arms, exit.arms)) {
					continue;
				}
				bool released = false;
				for (isize k = 0; k < exit.syncs; k++) {
					AtomicSync const &r = s.syncs[k];
					if (r.scope_exit) {
						continue;
					}
					released |= (r.deferred || (k > j && check_atomic_encloses(r.arms, exit.arms))) &&
					            check_atomic_order_releases(r.order) && check_atomic_may_be_same_object(r.object, object);
				}
				if (!released) {
					acquires = true;
					effect.shared &= a.shared;
				}
			}
		}
		if (acquires && releases) {
			effect.order = OdinAtomicMemoryOrder_acq_rel;
		} else if (acquires) {
			effect.order = OdinAtomicMemoryOrder_acquire;
		} else if (releases) {
			effect.order = OdinAtomicMemoryOrder_release;
		} else {
			continue;
		}

		Entity *root = object.root;
		if (root == nullptr) {
			// NOTE(bill): not known to what calls it either
		} else if ((root->flags & EntityFlag_Param) != 0) {
			for (isize k = 0; pt->kind == Type_Proc && pt->Proc.params != nullptr && k < pt->Proc.params->Tuple.variables.count; k++) {
				if (pt->Proc.params->Tuple.variables[k] == root) {
					effect.param = cast(i32)k;
				}
			}
			if (effect.param < 0) {
				continue;
			}
		} else if (!root->Variable.is_global && (root->flags & EntityFlag_Static) == 0) {
			continue;
		}
		array_add(&effects, effect);
	}
	map_set(&atomic_effects, decl, slice_from_array(effects));
}

gb_internal bool check_atomic_guard_held(Array<AtomicSync> const &syncs, AtomicAt const &access, AtomicObject const &guard, bool write) {
	TokenPos pos = ast_token(access.node).pos;
	for (AtomicSync const &a : syncs) {
		if (a.deferred || a.scope_exit || (write && a.shared) || !check_atomic_encloses(a.arms, access.arms)) {
			continue;
		}
		if (!check_atomic_order_acquires(a.order) || !check_atomic_may_be_same_object(a.object, guard)) {
			continue;
		}
		TokenPos at = a.pos;
		if (token_pos_cmp(at, pos) >= 0) {
			continue;
		}
		bool undone = false;
		for (AtomicSync const &r : syncs) {
			TokenPos rt = r.pos;
			undone |= !r.deferred && check_atomic_encloses(r.arms, access.arms) &&
			          token_pos_cmp(at, rt) < 0 && token_pos_cmp(rt, pos) < 0 &&
			          check_atomic_order_releases(r.order) && check_atomic_may_be_same_object(a.object, r.object);
		}
		if (!undone) {
			return true;
		}
	}
	return false;
}

gb_internal AtomicObject check_atomic_guard_object(Ast *node, Entity *guard, bool *skip) {
	if (guard->Variable.is_global || (guard->flags & EntityFlag_Static) != 0) {
		return AtomicObject{guard, {}};
	}
	Ast *x = unparen_expr(node);
	if (x != nullptr && x->kind == Ast_SelectorExpr) {
		AtomicObject recv = check_atomic_object(x->SelectorExpr.expr);
		if (recv.root != nullptr) {
			bool is_local_value = !recv.root->Variable.is_global &&
			                      (recv.root->flags & (EntityFlag_Static|EntityFlag_Param)) == 0 &&
			                      !is_type_pointer(recv.root->type);
			if (is_local_value) {
				*skip = true;
				return {};
			}
			return AtomicObject{recv.root, concatenate3_strings(temporary_allocator(), recv.path, str_lit("."), guard->token.string)};
		}
	}
	return {};
}

gb_internal void check_atomic_bodies(ProcInfo **procs, isize count) {
	TEMPORARY_ALLOCATOR_GUARD();
	for (isize i = 0; i < count; i++) {
		ProcInfo *pi = procs[i];
		Ast *body = pi->body;
		if (body == nullptr || !ast_file_analysis(body->file(), AnalysisFlag_Atomic)) {
			continue;
		}
		bool vet_access = (ast_file_vet_flags(body->file()) & VetFlag_AtomicAccess) != 0;
		if (!vet_access && !atomic_has_guarded) {
			continue;
		}
		AtomicScan s = {};
		s.reads          = array_make<AtomicAt>  (temporary_allocator(), 0, 0);
		s.writes         = array_make<AtomicAt>  (temporary_allocator(), 0, 0);
		s.guarded_reads  = array_make<AtomicAt>  (temporary_allocator(), 0, 0);
		s.guarded_writes = array_make<AtomicAt>  (temporary_allocator(), 0, 0);
		s.check_guarded  = atomic_has_guarded;
		s.syncs          = array_make<AtomicSync>(temporary_allocator(), 0, 0);
		s.scope_defers   = array_make<AtomicSync>(temporary_allocator(), 0, 0);
		s.arms           = array_make<AtomicArm> (temporary_allocator(), 0, 0);
		check_atomic_scan(&s, body, false);
		if ((!vet_access || (s.reads.count == 0 && s.writes.count == 0)) &&
		    s.guarded_reads.count == 0 && s.guarded_writes.count == 0) {
			continue;
		}

		ErrorInstantiations prev_instantiations = global_error_context.instantiations;
		global_error_context.instantiations = {pi->generated_from_polymorphic ? pi : pi->poly_parent, nullptr};
		if (vet_access) {
			for (AtomicAt const &at : s.writes) {
				if (check_atomic_synchronized(s.syncs, at, true)) {
					continue;
				}
				Ast *write = at.node;
				AtomicUses *uses = map_get(&atomic_uses, check_atomic_location(write));
				ERROR_BLOCK();
				gbString str = expr_to_string(write);
				error(write, "'%s' is written plainly, but it is accessed atomically, e.g. at %s", str, token_pos_to_string(ast_token(uses->first).pos));
				error_line("\tSuggestion: Write it with 'atomic_store_explicit(&%s, ..., .Relaxed)', or take a lock around it\n", str);
				gb_string_free(str);
			}
			for (AtomicAt const &at : s.reads) {
				if (check_atomic_synchronized(s.syncs, at, false)) {
					continue;
				}
				Ast *read = at.node;
				AtomicUses *uses = map_get(&atomic_uses, check_atomic_location(read));
				ERROR_BLOCK();
				gbString str = expr_to_string(read);
				error(read, "'%s' is read plainly, but it is accessed atomically, e.g. at %s", str, token_pos_to_string(ast_token(uses->first).pos));
				error_line("\tSuggestion: Read it with 'atomic_load_explicit(&%s, .Relaxed)', or take a lock around it\n", str);
				gb_string_free(str);
			}
		}
		for (AtomicAt const &at : s.guarded_writes) {
			Entity *loc = check_atomic_location(at.node);
			Entity *guard = entity_variable_cold(loc)->guarded_by;
			bool skip = false;
			AtomicObject guard_obj = check_atomic_guard_object(at.node, guard, &skip);
			if (skip || check_atomic_guard_held(s.syncs, at, guard_obj, true)) {
				continue;
			}
			ERROR_BLOCK();
			gbString str = expr_to_string(at.node);
			warning(at.node, "'%s' is written without holding its guard '%.*s'", str, LIT(guard->token.string));
			gb_string_free(str);
		}
		for (AtomicAt const &at : s.guarded_reads) {
			Entity *loc = check_atomic_location(at.node);
			Entity *guard = entity_variable_cold(loc)->guarded_by;
			bool skip = false;
			AtomicObject guard_obj = check_atomic_guard_object(at.node, guard, &skip);
			if (skip || check_atomic_guard_held(s.syncs, at, guard_obj, false)) {
				continue;
			}
			ERROR_BLOCK();
			gbString str = expr_to_string(at.node);
			warning(at.node, "'%s' is read without holding its guard '%.*s'", str, LIT(guard->token.string));
			gb_string_free(str);
		}
		global_error_context.instantiations = prev_instantiations;
	}
}

gb_internal void check_atomics(Checker *c) {
	TEMPORARY_ALLOCATOR_GUARD();

	auto atomics = array_make<CheckedAtomic>(heap_allocator());
	auto addresses = array_make<CheckedAddress>(heap_allocator());
	defer (array_free(&atomics));
	defer (array_free(&addresses));
	per_thread_array_gather(&c->info.checked_atomics_queue, &atomics);
	per_thread_array_gather(&c->info.checked_addresses_queue, &addresses);

	map_init(&atomic_uses, 0);
	defer ({
		map_destroy(&atomic_uses);
		atomic_uses = {};
	});

	PtrMap<DeclInfo *, AtomicProcedure> procedures = {};
	map_init(&procedures, 0);
	defer ({
		for (auto &entry : procedures) {
			map_destroy(&entry.value.places);
		}
		map_destroy(&procedures);
	});

	AtomicCallers callers = {};
	callers.c = c;
	defer (map_destroy(&callers.map));
	for (CheckedAtomic const &a : atomics) {
		bool fence = a.id == BuiltinProc_atomic_thread_fence || a.id == BuiltinProc_atomic_signal_fence;
		bool weak  = a.id == BuiltinProc_atomic_compare_exchange_weak || a.id == BuiltinProc_atomic_compare_exchange_weak_explicit;
		if (a.decl == nullptr || !(fence || weak || a.futex == ProcedureFutex_Wake)) {
			continue;
		}
		AtomicProcedure *p = check_atomic_procedure(&procedures, a.decl);
		if (!fence) {
			continue;
		}
		Array<Ast *> *acquires = &p->acquires;
		Array<Ast *> *releases = &p->releases;
		if (a.id == BuiltinProc_atomic_signal_fence) {
			acquires = &p->signal_acquires;
			releases = &p->signal_releases;
		}
		OdinAtomicMemoryOrder order = check_atomic_order_of(a.call->CallExpr.args[0]);
		if (check_atomic_order_acquires(order)) {
			array_add(acquires, a.call);
		}
		if (check_atomic_order_releases(order)) {
			array_add(releases, a.call);
		}
	}

	PtrSet<DeclInfo *> covered_acquire = {};
	PtrSet<DeclInfo *> covered_release = {};
	defer (ptr_set_destroy(&covered_acquire));
	defer (ptr_set_destroy(&covered_release));
	for (auto &entry : procedures) {
		AtomicProcedure *p = &entry.value;
		for (auto const &place : p->places) {
			Entity *e = entity_of_node(place.key->CallExpr.proc);
			if (e == nullptr || e->kind != Entity_Procedure || e->decl_info == nullptr) {
				continue;
			}
			if (check_atomic_fenced(p, p->acquires, place.key, true)) {
				check_atomic_cover(&covered_acquire, e->decl_info);
			}
			if (check_atomic_fenced(p, p->releases, place.key, false)) {
				check_atomic_cover(&covered_release, e->decl_info);
			}
		}
	}

	auto write_sites    = array_make<AtomicSite>  (temporary_allocator(), 0, 0);
	auto wake_sites     = array_make<AtomicSite>  (temporary_allocator(), 0, 0);
	auto relaxed_reads  = array_make<AtomicSite>  (temporary_allocator(), 0, 0); // which nothing acquires for, yet
	auto relaxed_writes = array_make<AtomicSite>  (temporary_allocator(), 0, 0);
	auto accesses       = array_make<AtomicAccess>(temporary_allocator(), 0, 0);

	PtrSet<Ast *> operated = {};
	ptr_set_init(&operated, atomics.count);
	defer (ptr_set_destroy(&operated));

	PtrMap<Entity *, AtomicLocal> locals = {};
	map_init(&locals, 0);
	defer (map_destroy(&locals));

	PtrMap<Entity *, Ast *> volatiles = {};
	map_init(&volatiles, 0);
	defer (map_destroy(&volatiles));

	PtrMap<Ast *, Entity *> rmw_barriers = {};
	map_init(&rmw_barriers, 0);
	defer (map_destroy(&rmw_barriers));

	for (CheckedAtomic const &a : atomics) {
		if (a.id == BuiltinProc_atomic_thread_fence || a.id == BuiltinProc_atomic_signal_fence) {
			continue;
		}
		if (a.id == BuiltinProc_volatile_load || a.id == BuiltinProc_volatile_store) {
			// NOTE(bill): the access is not atomic nor taking its address elsewhere
			Ast *ptr = check_atomic_call_address(a.call);
			if (ptr == nullptr) {
				continue;
			}
			ptr_set_add(&operated, ptr);
			if (Entity *e = check_atomic_location(ptr->UnaryExpr.expr)) {
				Ast *site = nullptr;
				if (Ast **found = map_get(&volatiles, e)) {
					site = *found;
				}
				check_atomic_first(&site, a.call);
				map_set(&volatiles, e, site);
			}
			continue;
		}
		Ast *call = a.call;
		Ast *ptr = check_atomic_call_address(call);
		if (ptr == nullptr) {
			continue;
		}
		ptr_set_add(&operated, ptr);

		// NOTE(bill): this means it not a "true" futex
		// as waiting with a timeout on what nothing wakes is deliberate
		Entity *l = nullptr;
		if (a.futex == ProcedureFutex_None) {
			l = check_atomic_local(ptr->UnaryExpr.expr);
		}
		if (l != nullptr && a.decl != nullptr) {
			AtomicLocal local = {};
			local.decl = a.decl;
			if (AtomicLocal *found = map_get(&locals, l)) {
				local = *found;
			}
			local.count += 1;
			check_atomic_first(&local.first, call);
			map_set(&locals, l, local);
		}
		Entity *e = check_atomic_location(ptr->UnaryExpr.expr);
		if (e == nullptr) {
			continue;
		}

		// what the operation does, with the orderings it has, explicitly or by default
		bool explicit_order = true;
		OdinAtomicMemoryOrder order = OdinAtomicMemoryOrder_seq_cst;
		OdinAtomicMemoryOrder failure = OdinAtomicMemoryOrder_relaxed;
		bool reads  = true;
		bool writes = true;
		switch (a.futex) {
		case ProcedureFutex_None:
			switch (a.id) {
			case BuiltinProc_atomic_store:
				explicit_order = false;
				reads = false;
				break;
			case BuiltinProc_atomic_store_explicit:
				order = check_atomic_order_of(call->CallExpr.args[2]);
				reads = false;
				break;
			case BuiltinProc_atomic_load:
				explicit_order = false;
				writes = false;
				break;
			case BuiltinProc_atomic_load_explicit:
				order = check_atomic_order_of(call->CallExpr.args[1]);
				writes = false;
				break;
			case BuiltinProc_atomic_add_explicit:
			case BuiltinProc_atomic_sub_explicit:
			case BuiltinProc_atomic_and_explicit:
			case BuiltinProc_atomic_nand_explicit:
			case BuiltinProc_atomic_or_explicit:
			case BuiltinProc_atomic_xor_explicit:
			case BuiltinProc_atomic_exchange_explicit:
				order = check_atomic_order_of(call->CallExpr.args[2]);
				break;
			case BuiltinProc_atomic_compare_exchange_strong_explicit:
			case BuiltinProc_atomic_compare_exchange_weak_explicit:
				order   = check_atomic_order_of(call->CallExpr.args[3]);
				failure = check_atomic_order_of(call->CallExpr.args[4]);
				break;
			default:
				explicit_order = false;
				break;
			}
			break;
		case ProcedureFutex_Wait:
			explicit_order = false;
			order = OdinAtomicMemoryOrder_relaxed;
			writes = false;
			break;
		case ProcedureFutex_Wake:
			if (a.decl != nullptr) {
				array_add(&wake_sites, AtomicSite{e, call, a.decl});
			}
			continue;
		}

		AtomicProcedure *p = nullptr;
		if (a.decl != nullptr) {
			p = map_get(&procedures, a.decl);
		}

		AtomicUses uses = {};
		if (AtomicUses *found = map_get(&atomic_uses, e)) {
			uses = *found;
		} else {
			// what is foreign or exported may be accessed by what is not checked
			uses.escaped = e->Variable.is_foreign || e->Variable.is_export;
		}

		// seq_cst, by default or not, is not asked for as acquire or release ordering is, so it is never reported
		bool reported = explicit_order && order != OdinAtomicMemoryOrder_seq_cst && ast_file_analysis(call->file(), AnalysisFlag_Atomic);
		if (a.futex == ProcedureFutex_None && a.decl != nullptr && reads != writes) {
			array_add(&accesses, AtomicAccess{e, check_atomic_index(ptr->UnaryExpr.expr), call, a.decl, writes, order == OdinAtomicMemoryOrder_seq_cst});
		}
		if (a.futex == ProcedureFutex_None && reads && writes && check_atomic_order_acquires(order) && check_atomic_order_releases(order)) {
			map_set(&rmw_barriers, call, e);
		}

		check_atomic_first(&uses.first, call);
		check_atomic_sized(&uses.smallest, call, false);
		check_atomic_sized(&uses.largest, call, true);

		if (reads && !writes) {
			check_atomic_first(&uses.load, call);
		}
		if (writes && !reads) {
			check_atomic_first(&uses.store, call);
		}

		if (reads) {
			bool acquires = check_atomic_order_acquires(order) || check_atomic_order_acquires(failure);
			if (!acquires && p != nullptr) {
				acquires = check_atomic_fenced(p, p->acquires, call, true);
			}
			if (!acquires && a.decl != nullptr) {
				acquires = ptr_set_exists(&covered_acquire, a.decl);
			}
			uses.acquires |= acquires;
			if (!acquires && a.decl != nullptr) {
				array_add(&relaxed_reads, AtomicSite{e, call, a.decl});
			}
			if (reported && check_atomic_order_acquires(order)) {
				check_atomic_first(&uses.asks_acquire, call);
			}
		}
		if (writes) {
			if (a.decl != nullptr) {
				array_add(&write_sites, AtomicSite{e, call, a.decl});
			}
			bool releases = check_atomic_order_releases(order);
			if (!releases && p != nullptr) {
				releases = check_atomic_fenced(p, p->releases, call, false);
			}
			if (!releases && a.decl != nullptr) {
				releases = ptr_set_exists(&covered_release, a.decl);
			}
			uses.releases |= releases;
			if (!releases && a.decl != nullptr) {
				array_add(&relaxed_writes, AtomicSite{e, call, a.decl});
			}
			if (reported && check_atomic_order_releases(order)) {
				check_atomic_first(&uses.asks_release, call);
			}
		}
		map_set(&atomic_uses, e, uses);
	}

	for (CheckedAddress const &a : addresses) {
		if (ptr_set_exists(&operated, a.node)) {
			continue;
		}
		if (AtomicUses *uses = map_get(&atomic_uses, a.location)) {
			uses->escaped = true;
		}
	}

	if (!global_ignore_warnings()) {
		auto reports = array_make<AtomicReport>(temporary_allocator(), 0, 0);
		for (auto const &entry : atomic_uses) {
			AtomicUses const &uses = entry.value;
			if (check_atomic_call_size(uses.smallest) != check_atomic_call_size(uses.largest) && ast_file_analysis(uses.largest->file(), AnalysisFlag_Atomic)) {
				array_add(&reports, AtomicReport{AtomicReport_MixedSize, uses.largest, uses.smallest});
			}
			if (uses.escaped) {
				continue;
			}

			if (entity_variable_cold(entry.key)->thread_local_model.len != 0) {
				if (ast_file_analysis(uses.first->file(), AnalysisFlag_Atomic)) {
					array_add(&reports, AtomicReport{AtomicReport_ThreadLocal, uses.first, nullptr});
				}
				continue;
			}

			// asking for acquire ordering acquires, so at most one of these
			// a fence within what is called is only looked for here, as finding what each call may reach is not cheap
			if (uses.asks_release != nullptr && uses.load != nullptr && !uses.acquires && !check_atomic_fence_called(&procedures, &callers, relaxed_reads, entry.key, true)) {
				array_add(&reports, AtomicReport{AtomicReport_Release, uses.asks_release, uses.load});
			} else if (uses.asks_acquire != nullptr && uses.store != nullptr && !uses.releases && !check_atomic_fence_called(&procedures, &callers, relaxed_writes, entry.key, false)) {
				array_add(&reports, AtomicReport{AtomicReport_Acquire, uses.asks_acquire, uses.store});
			}
		}

		for (CheckedAtomic const &a : atomics) {
			if (a.id != BuiltinProc_atomic_compare_exchange_weak && a.id != BuiltinProc_atomic_compare_exchange_weak_explicit) {
				continue;
			}
			if (a.decl == nullptr || !ast_file_analysis(a.call->file(), AnalysisFlag_Atomic)) {
				continue;
			}

			bool discards = a.call->CallExpr.optional_ok_one || !is_type_tuple(a.call->tav.type);
			AtomicProcedure *p = map_get(&procedures, a.decl);
			if (!discards && p != nullptr) {
				AtomicPlace *place = map_get(&p->places, a.call);
				discards = place != nullptr && place->discards;
			}
			if (discards) {
				array_add(&reports, AtomicReport{AtomicReport_WeakIgnored, a.call, nullptr});
			}
		}

		// NOTE(bill): A wake is early when the procedure only writes what it wakes after it and calls nothing before it which does
		for (AtomicSite const &wake : wake_sites) {
			AtomicProcedure *p = map_get(&procedures, wake.decl);
			if (p == nullptr || !ast_file_analysis(wake.call->file(), AnalysisFlag_Atomic)) {
				continue;
			}
			bool written = false;
			Ast *after = nullptr;
			for (AtomicSite const &w : write_sites) {
				if (w.location != wake.location || w.decl != wake.decl) {
					continue;
				}
				if (check_atomic_may_precede(p, w.call, wake.call)) {
					written = true;
				} else if (check_atomic_may_precede(p, wake.call, w.call)) {
					check_atomic_first(&after, w.call);
				}
			}
			if (written || after == nullptr) {
				continue;
			}
			PtrSet<DeclInfo *> reached = {};
			for (auto const &place : p->places) {
				Entity *e = entity_of_node(place.key->CallExpr.proc);
				if (e != nullptr && e->kind == Entity_Procedure && e->decl_info != nullptr && check_atomic_may_precede(p, place.key, wake.call)) {
					check_atomic_cover(&reached, e->decl_info);
				}
			}
			for (AtomicSite const &w : write_sites) {
				written |= w.location == wake.location && ptr_set_exists(&reached, w.decl);
			}
			ptr_set_destroy(&reached);
			if (!written) {
				array_add(&reports, AtomicReport{AtomicReport_WakeEarly, wake.call, after});
			}
		}

		PtrSet<DeclInfo *> walked = {};
		for (auto const &entry : locals) {
			DeclInfo *decl = entry.value.decl;
			if (decl->proc->proc_info == nullptr || ptr_set_update(&walked, decl)) {
				continue;
			}
			AtomicScan s = {};
			s.reads        = array_make<AtomicAt>  (temporary_allocator(), 0, 0);
			s.writes       = array_make<AtomicAt>  (temporary_allocator(), 0, 0);
			s.syncs        = array_make<AtomicSync>(temporary_allocator(), 0, 0);
			s.scope_defers = array_make<AtomicSync>(temporary_allocator(), 0, 0);
			s.arms         = array_make<AtomicArm> (temporary_allocator(), 0, 0);
			s.locals       = &locals;
			check_atomic_scan(&s, decl->proc->proc_info->body, false);
		}
		ptr_set_destroy(&walked);
		for (auto const &entry : locals) {
			if (entry.value.addressed == entry.value.count && ast_file_analysis(entry.value.first->file(), AnalysisFlag_Atomic)) {
				array_add(&reports, AtomicReport{AtomicReport_Local, entry.value.first, nullptr});
			}
		}

		for (auto const &entry : volatiles) {
			AtomicUses *uses = map_get(&atomic_uses, entry.key);
			if (uses != nullptr && ast_file_analysis(entry.value->file(), AnalysisFlag_Atomic)) {
				array_add(&reports, AtomicReport{AtomicReport_Volatile, entry.value, uses->first});
			}
		}

		// each store followed by a load of something else within a procedure, which a reverse pair, in another, makes
		// a problem unless both are ordered by .Seq_Cst
		array_sort(accesses, check_atomic_access_cmp);
		auto store_loads = array_make<AtomicStoreLoad>(temporary_allocator(), 0, 0);
		for_array(i, accesses) {
			AtomicAccess const &store = accesses[i];
			if (!store.store) {
				continue;
			}
			for (isize j = i+1; j < accesses.count && accesses[j].decl == store.decl; j++) {
				AtomicAccess const &load = accesses[j];
				bool distinct = load.location != store.location || (load.index >= 0 && store.index >= 0 && load.index != store.index);
				if (!load.store && distinct) {
					array_add(&store_loads, AtomicStoreLoad{&store, &load});
				}
			}
		}
		array_sort(store_loads, check_atomic_store_load_cmp);
		for (isize i = 0; i < store_loads.count; /**/) {
			isize start = i;
			while (i < store_loads.count && check_atomic_store_load_cmp(&store_loads[i], &store_loads[start]) == 0) {
				i += 1;
			}
			AtomicStoreLoad const &x = store_loads[start];

			if (check_atomic_access_key_cmp(x.store, x.load) > 0) {
				continue;
			}

			AtomicAccess reverse_store = {};
			AtomicAccess reverse_load  = {};
			reverse_store.location = x.load->location;
			reverse_store.index    = x.load->index;
			reverse_load.location  = x.store->location;
			reverse_load.index     = x.store->index;

			AtomicStoreLoad reverse = {&reverse_store, &reverse_load};

			isize lo = 0;
			isize hi = store_loads.count;

			while (lo < hi) {
				isize mid = lo + (hi-lo)/2;
				if (check_atomic_store_load_cmp(&store_loads[mid], &reverse) < 0) {
					lo = mid+1;
				} else {
					hi = mid;
				}
			}
			isize end = lo;
			while (end < store_loads.count && check_atomic_store_load_cmp(&store_loads[end], &reverse) == 0) {
				end += 1;
			}
			if (lo == end) {
				continue;
			}

			// NOTE(bill): the first store which .Seq_Cst does not order on either side, and the first store of the other side
			Ast *x_unordered = nullptr;
			Ast *y_unordered = nullptr;
			Ast *x_first = nullptr;
			Ast *y_first = nullptr;
			for (isize kx = start; kx < i; kx++) {
				AtomicStoreLoad const &sl_x = store_loads[kx];
				AtomicProcedure *px = check_atomic_procedure(&procedures, sl_x.store->decl);
				if (!check_atomic_may_precede(px, sl_x.store->call, sl_x.load->call)) {
					continue;
				}
				if (!check_atomic_cfg_may_reach(px, sl_x.store->call, sl_x.load->call)) {
					continue;
				}
				check_atomic_first(&x_first, sl_x.store->call);
				bool x_seq = check_atomic_seq_cst_ordered(&procedures, sl_x);
				for (isize ky = lo; ky < end; ky++) {
					AtomicStoreLoad const &sl_y = store_loads[ky];
					AtomicProcedure *py = check_atomic_procedure(&procedures, sl_y.store->decl);
					if (!check_atomic_may_precede(py, sl_y.store->call, sl_y.load->call)) {
						continue;
					}
					if (!check_atomic_cfg_may_reach(py, sl_y.store->call, sl_y.load->call)) {
						continue;
					}
					check_atomic_first(&y_first, sl_y.store->call);
					bool y_seq = check_atomic_seq_cst_ordered(&procedures, sl_y);
					if (x_seq && y_seq) {
						continue;
					}
					if (check_atomic_pair_mutually_ordered(&procedures, &rmw_barriers, sl_x, sl_y)) {
						continue;
					}
					if (!x_seq) {
						check_atomic_first(&x_unordered, sl_x.store->call);
					}
					if (!y_seq) {
						check_atomic_first(&y_unordered, sl_y.store->call);
					}
				}
			}
			if (x_first == nullptr || y_first == nullptr) {
				continue;
			}
			Ast *site = x_unordered;
			Ast *other = y_first;
			if (site == nullptr || (y_unordered != nullptr && token_pos_cmp(ast_token(y_unordered).pos, ast_token(site).pos) < 0)) {
				site = y_unordered;
				other = x_first;
			}
			if (site != nullptr && ast_file_analysis(site->file(), AnalysisFlag_Atomic)) {
				array_add(&reports, AtomicReport{AtomicReport_StoreLoad, site, other});
			}
		}

		// NOTE(bill): In order and once for what is at the same place in each instantiation of a polymorphic procedure
		array_sort(reports, check_atomic_report_cmp);
		for_array(i, reports) {
			AtomicReport const &r = reports[i];
			if (i > 0 && reports[i-1].kind == r.kind && ast_token(reports[i-1].site).pos == ast_token(r.site).pos) {
				continue;
			}

			ERROR_BLOCK();
			if (r.kind == AtomicReport_WeakIgnored) {
				gbString name = expr_to_string(r.site->CallExpr.proc);
				warning(r.site, "'%s' may fail even when the value matches, so only its second result says whether it stored", name);
				error_line("\tSuggestion: Use its second result, or the strong form when it is not retried\n");
				gb_string_free(name);
				continue;
			}
			if (r.kind == AtomicReport_ThreadLocal) {
				Entity *e = check_atomic_location(check_atomic_call_address(r.site)->UnaryExpr.expr);
				warning(r.site, "'%.*s' is @(thread_local) and its address is not taken, so only its own thread can access it, and the atomics on it order nothing", LIT(e->token.string));
				error_line("\tSuggestion: If it is meant to be shared between threads, it cannot be @(thread_local)\n");
				continue;
			}
			if (r.kind == AtomicReport_Local) {
				Entity *l = check_atomic_local(check_atomic_call_address(r.site)->UnaryExpr.expr);
				warning(r.site, "The address of '%.*s' is only taken by atomic operations, so nothing else can access it, and they order nothing", LIT(l->token.string));
				error_line("\tSuggestion: To keep its accesses from being optimized away, use 'volatile_load' and 'volatile_store', which order nothing between threads\n");
				error_line("\t            If it is meant to be shared, it may be a copy of what is\n");
				continue;
			}

			gbString str = expr_to_string(check_atomic_call_address(r.site)->UnaryExpr.expr);
			char const *other = token_pos_to_string(ast_token(r.other).pos);

			AtomicProcedure *p = nullptr;
			for (auto &entry : procedures) {
				if (map_get(&entry.value.places, r.other) != nullptr) {
					p = &entry.value;
					break;
				}
			}

			switch (r.kind) {
			case AtomicReport_Release: {
				warning(r.site, "'%s' is written with release ordering, but it is only loaded with relaxed ordering, so the release orders nothing", str);
				Entity *e = entity_of_node(r.other->CallExpr.proc);
				if (e != nullptr && e->kind == Entity_Procedure && entity_procedure_cold(e)->futex == ProcedureFutex_Wait) {
					error_line("\tSuggestion: A futex wait does not acquire, so load it with .Acquire after the wait at %s, or write it with .Relaxed\n", other);
				} else {
					error_line("\tSuggestion: Load it with .Acquire, e.g. at %s, or write it with .Relaxed\n", other);
				}
				if (p != nullptr && check_atomic_fenced(p, p->signal_acquires, r.other, true)) {
					error_line("\t            'atomic_signal_fence' only orders against a signal handler on the same thread, unlike 'atomic_thread_fence'\n");
				}
				break;
			}
			case AtomicReport_Acquire:
				warning(r.site, "'%s' is read with acquire ordering, but it is only stored with relaxed ordering, so the acquire orders nothing", str);
				error_line("\tSuggestion: Store it with .Release, e.g. at %s, or read it with .Relaxed\n", other);
				if (p != nullptr && check_atomic_fenced(p, p->signal_releases, r.other, false)) {
					error_line("\t            'atomic_signal_fence' only orders against a signal handler on the same thread, unlike 'atomic_thread_fence'\n");
				}
				break;
			case AtomicReport_WakeEarly:
				warning(r.site, "'%s' is woken before it is written, so what waits on it may see it unchanged and sleep again", str);
				error_line("\tSuggestion: Wake it after the write at %s\n", other);
				break;
			case AtomicReport_MixedSize:
				warning(check_atomic_call_pointer(r.site), "'%s' is accessed atomically as %lld bytes, but as %lld bytes at %s, which C11 leaves undefined", str, cast(long long)check_atomic_call_size(r.site), cast(long long)check_atomic_call_size(r.other), other);
				error_line("\tSuggestion: Access it atomically with one size everywhere\n");
				break;
			case AtomicReport_StoreLoad: {
				gbString other_str = expr_to_string(check_atomic_call_address(r.other)->UnaryExpr.expr);
				warning(check_atomic_call_address(r.site), "'%s' is stored and then '%s' loaded, while the reverse is done at %s, so both loads may read what was there before", str, other_str, other);
				error_line("\tSuggestion: Use .Seq_Cst for these stores and loads, or 'atomic_thread_fence(.Seq_Cst)' between each store and the load after it\n");
				gb_string_free(other_str);
				break;
			}
			case AtomicReport_Volatile: {
				gbString name = expr_to_string(r.site->CallExpr.proc);
				warning(r.site, "'%s' is accessed with '%s', which is not atomic, but it is accessed atomically, e.g. at %s", str, name, other);
				if (r.site->CallExpr.args.count == 1) {
					error_line("\tSuggestion: Use 'atomic_load_explicit' instead, with .Relaxed ordering or stronger\n");
				} else {
					error_line("\tSuggestion: Use 'atomic_store_explicit' instead, with .Relaxed ordering or stronger\n");
				}
				gb_string_free(name);
				break;
			}
			default:
				// what is reported above, or nothing
				GB_PANIC("Unhandled AtomicReportKind");
				break;
			}
			gb_string_free(str);
		}
	}

	auto guarded = array_make<Entity *>(heap_allocator());
	defer (array_free(&guarded));
	per_thread_array_gather(&c->info.guarded_entities_queue, &guarded);
	atomic_has_guarded = false;
	for (Entity *ge : guarded) {
		if (entity_variable_cold(ge)->guarded_by == nullptr && entity_variable_cold(ge)->guarded_by_expr != nullptr) {
			Ast *gexpr = unparen_expr(entity_variable_cold(ge)->guarded_by_expr);
			Entity *guard = nullptr;
			if (gexpr != nullptr && gexpr->kind == Ast_Ident && ge->scope != nullptr) {
				guard = scope_lookup(ge->scope, gexpr->Ident.interned, gexpr->Ident.hash);
			}
			if (guard == nullptr || guard->kind != Entity_Variable) {
				error(entity_variable_cold(ge)->guarded_by_expr, "Invalid @(guarded_by=...) target; expected a mutex variable");
			} else {
				entity_variable_cold_mut(ge)->guarded_by = guard;
			}
		}
		if (entity_variable_cold(ge)->guarded_by != nullptr) {
			atomic_has_guarded = true;
		}
	}
	defer (atomic_has_guarded = false);

	bool vetted = (build_context.vet_flags & VetFlag_AtomicAccess) != 0;
	for (auto const &entry : c->info.files) {
		AstFile *f = entry.value;
		vetted |= f->vet_flags_set && (f->vet_flags & VetFlag_AtomicAccess) != 0;
	}
	if ((!vetted || atomic_uses.count == 0) && !atomic_has_guarded) {
		return;
	}

	map_init(&atomic_effects, 0);
	defer ({
		map_destroy(&atomic_effects);
		atomic_effects = {};
	});
	PtrSet<DeclInfo *> inferring = {};
	defer (ptr_set_destroy(&inferring));
	PtrMap<DeclInfo *, Array<DeclInfo *> > *callers_of = check_atomic_callers(&callers);
	auto queue = array_make<DeclInfo *>(temporary_allocator(), 0, 16);
	for (auto const &entry : *callers_of) {
		Entity *e = entry.key->entity;
		if (e == nullptr || e->kind != Entity_Procedure || entity_procedure_cold(e)->synchronizes == OdinAtomicMemoryOrder_relaxed) {
			continue;
		}
		for (DeclInfo *caller : entry.value) {
			if (!ptr_set_update(&inferring, caller)) {
				array_add(&queue, caller);
			}
		}
	}
	for (isize i = 0; i < queue.count; i++) {
		Array<DeclInfo *> *found = map_get(callers_of, queue[i]);
		for (isize j = 0; found != nullptr && j < found->count; j++) {
			if (!ptr_set_update(&inferring, (*found)[j])) {
				array_add(&queue, (*found)[j]);
			}
		}
	}
	FOR_PTR_SET(decl, inferring) {
		check_atomic_infer(&inferring, decl);
	}

	auto procs = array_make<ProcInfo *>(heap_allocator());
	defer (array_free(&procs));
	for (PerThreadArraySlot<ProcInfo *> &slot : c->info.checked_bodies_queue.slots) {
		array_add_elems(&procs, slot.array.data, slot.array.count);
	}
	if (!build_context.no_threaded_checker && build_context.thread_count > 1) {
		thread_pool_for_chunks(procs.data, procs.count, 1024, check_atomic_bodies);
	} else {
		check_atomic_bodies(procs.data, procs.count);
	}
}
