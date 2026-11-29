#include "Context.h"
#include "kaba.h"
#include "Interpreter.h"
#include "parser/Parser.h"
#include "parser/concretifier/Concretifier.h"
#include "template/template.h"
#include "compiler/Compiler.h"
#include "dynamic/dynamic.h"
#include <lib/os/msg.h>
#include <lib/os/app.h>
#include <lib/os/file.h>
#include <lib/os/filesystem.h>
#include <lib/any/any.h>

#include "parser/import.h"
#if HAS_LIB_DL
#include <dlfcn.h>
#endif

namespace kaba {

VirtualTable* get_vtable(const VirtualBase *p);

extern Array<shared<Module>> loading_module_stack;


Exception::Exception(const string &_message, const string &_expression, int _line, int _column, int _offset, Module *s) :
	Asm::Exception(_message, _expression, _line, _column, _offset)
{
	filename = s->filename;
}

Exception::Exception(const Asm::Exception &e, Module *s, Function *f) :
	Asm::Exception(e)
{
	filename = s->filename;
	text = format("assembler: %s, %s", message(), f->long_name());
}

Exception::Exception(const Exception& e) :
	Asm::Exception(e.text, e.expression, e.line, e.column, e.offset)
{
	filename = e.filename;
	if (e.parent.get())
		parent = new Exception(*e.parent.get());
}

string Exception::message() const {
	string m;
	if (expression != "")
		m += format("\"%s\": ", expression);
	m += text;

	auto location = [] (const Exception &e) {
		if (e.line >= 0)
			return format("%s, line %d", e.filename, e.line + 1);
		return str(e.filename);
	};

	Array<string> locations;
	locations.add(location(*this));

	auto ee = parent.get();
	while (ee) {
		locations.add(location(*ee));
		ee = ee->parent.get();
	}
	locations.reverse();
	return m + "\nat: " + implode(locations, "\nimported at: ");
}


Path absolute_module_path(const Path &filename) {
	if (filename.is_relative())
		return (config.directory | filename).absolute().canonical();
	else
		return filename.absolute().canonical();
}

Context::Context() {
	_installation_root = os::app::home_directory | ".kaba";
	template_manager = new TemplateManager(this);
	global_package = new Package("-global-", "", Path::EMPTY, this);
}

Context::~Context() {
    Context::clean_up();
}

xfer<Context> Context::create_new_context() const {
	return create();
}

void try_import_dynamic_library_for_package(Package* p, Context* ctx) {
	const Path dir = p->directory;
#if HAS_LIB_DL
#ifdef OS_MAC
	auto files = os::fs::search(dir, "lib*.dylib", "f");
#elif defined(OS_LINUX)
	auto files = os::fs::search(dir, "lib*.so", "f");
#else
	auto files = os::fs::search(dir, "lib*.dll", "f");
#endif

	if (files.num == 1) {
		Exporter e(p);
		auto handle = dlopen((dir | files[0]).c_str(), RTLD_NOW|RTLD_LOCAL);
		typedef void t_f(Exporter*);
		if (auto f = (t_f*)dlsym(handle, "export_symbols")) {
			(*f)(&e);
		} else {
			msg_error(format("found dynamic library %s, but no 'export_symbols()'", dir | files[0]));
		//	s->do_error_link("can't load symbol '" + name + "' from library " + libname);
		}
		typedef void* t_f2(const string&);
		if (auto f = (t_f2*)dlsym(handle, "export_globals")) {
			p->get_global_symbol = f;
		}
	}
#endif
}

Package* Context::get_package_for(const Path& path) {
	if (path.extension() != "kaba")
		return global_package.get();
	// already loaded?
	for (const auto p: weak(external_packages))
		if (path.is_in(p->directory))
			return p;

	return load_package_for(path);
}

Package* Context::load_package_for(const Path& path) {
	Path dir = path.absolute().canonical();
	for (int i=0; i<5; i++) {
		if (auto p = try_load_package_dir(dir))
			return p;
		dir = dir.parent();
	}

	return global_package.get();
}


Package* Context::try_load_package_dir(const Path& dir) {
	// is a package directory?
	if (!os::fs::exists(dir | ".kaba-package"))
		return nullptr;


	// new package
	auto package = new Package(dir.basename(), "0", dir, this);
	external_packages.add(package);

	if (config.show_filenames)
		msg_write(format("loading package  %s   %s", package->name, dir));

	// parse info
	{
		auto s = os::fs::read_text(dir | ".kaba-package");
		for (const auto& l: s.explode("\n"))
			if (l.head(8) == "version ")
				package->version = l.sub(8);
	}

	if (!config.allow_compilation)
		return package;

	// package init override?
	for (const auto& init: package_inits)
		if (init.dir == dir) {
			Exporter exporter(package);
			if (init.f)
				init.f(&exporter);
			return package;
		}

	// dll?
	try_import_dynamic_library_for_package(package, this);
	return package;
}

Package::Package(const string& _name, const string& _version, const Path& _directory, Context* ctx) {
	context = ctx;
	name = _name;
	base_name = name.explode("@")[0];
	version = _version;
	directory = _directory;
	directory_dynamic = ctx->installation_root() | name;
	is_installed = (directory == default_directory(context));
	is_internal = directory.is_empty();
	external = new ExternalLinkData(this);
}

bool Package::matches(const string& _name) const {
	return _name == name or _name == base_name;
}

Path Package::default_directory(Context* ctx) const {
	return ctx->packages_root() | name;
}

shared<Module> Package::create_empty_module(const Path &filename) {
	shared s = context->create_empty_module(filename);
	s->package = this;
	return s;
}

shared<Module> Context::_load_module_throw(const Path& filename, bool just_analyse) {
	//msg_write("loading " + filename.str());
	config.allow_compilation = !just_analyse;

	auto _filename = absolute_module_path(filename);

	// already loaded?
	for (auto ps: public_modules)
		if (ps->filename == _filename)
			return ps;

	// in package?
	auto p = get_package_for(filename);

	// load
	auto module = p->create_empty_module(filename);
	module->load(filename, just_analyse);

	// store module in database
	public_modules.add(module);
	return module;
}

shared<Module> Context::_create_module_for_source_throw(const string& source, const Path& filename, bool just_analyse) {
	config.allow_compilation = !just_analyse;
    auto module = create_empty_module(filename);
	module->just_analyse = just_analyse;
	module->filename = filename;
	module->tree->parser = new Parser(module->tree.get());
	module->tree->default_import();
	module->tree->parser->parse_buffer(source, just_analyse);
	created_modules.add(module);

	if (!just_analyse)
		Compiler::compile(module.get());

	return module;
}

void exception_to_errors(const Exception& e, Array<CompilerError>& errors) {
	errors.clear();
	CompilerError ee;
	ee.message = e.message();
	auto _e = &e;
	while (_e) {
		ErrorLocation l;
		l.filename = _e->filename;
		l.expression = _e->expression;
		l.line = _e->line;
		l.column = _e->column;
		l.offset = 0;//_e->offset;
		ee.locations.add(l);
		_e = _e->parent.get();
	}
	errors.add(ee);
}

base::result<shared<Module>> Context::load_module(const Path& filename, CompilerFlags flags) {
	try {
		return _load_module_throw(filename, flags == CompilerFlags::JustParse);
	} catch (Exception& e) {
		exception_to_errors(e, last_compiler_errors);
		return base::Error(e.message());
	}
}

base::result<shared<Module>> Context::create_module_for_source(const string& source, const Path& filename, CompilerFlags flags) {
	try {
		return _create_module_for_source_throw(source, filename, flags == CompilerFlags::JustParse);
	} catch (Exception& e) {
		exception_to_errors(e, last_compiler_errors);
		return base::Error(e.message());
	}
}

shared<Module> Context::create_empty_module(const Path &filename) {
	shared s = new Module(this, filename);
	s->package = get_package_for(filename);
    return s;
}

/*void Context::remove_module(Module *s) {

	// remove from normal list
	for (int i=0;i<public_modules.num;i++)
		if (public_modules[i] == s)
			public_modules.erase(i);
}*/

base::result_void Context::execute_single_command(const string &cmd) {
	try {
		_execute_single_command_throw(cmd);
	} catch (Exception& e) {
		exception_to_errors(e, last_compiler_errors);
		return base::Error(e.message());
	}
	return base::result_success();
}

// bad:  should clean up in case of errors!
void Context::_execute_single_command_throw(const string &cmd) {
	if (cmd.num < 1)
		return;
	//msg_write("command: " + cmd);

    auto s = create_empty_module("<command-line>");
	loading_module_stack.add(s);
	auto tree = s->tree.get();
	tree->default_import();
	auto parser = new Parser(tree);
	tree->parser = parser;


	for (const auto& name: additional_import_packages) {
		auto source = resolve_import_source(parser, {name}, -1);
		tree->import_data_single_item(source, name, -1, false);
	}

// find expressions
	parser->Exp.analyse(tree, cmd);
	if (parser->Exp.empty()) {
		//clear_exp_buffer(&ps->Exp);
		return;
	}
	
	for (auto p: weak(internal_packages))
		if (!p->auto_import)
			tree->import_data_single_item({p->main_module, true}, str(p->main_module->filename), -1, false);

// analyse syntax

	// create a main() function
	Function *func = tree->add_function("--command-func--", common_types._void, tree->base_class, Flags::Static);
	func->_var_size = 0; // set to -1...

	parser->Exp.reset_walker();

	// parse
	func->block_node->type = common_types.unknown;
	parser->parse_abstract_complete_command_into_block(func->block_node.get());
	if (config.verbose) {
		msg_write("ABSTRACT SINGLE:");
		func->block_node->show();
	}
	parser->realize_tree(func->block_node.get());
	parser->con.concretify_node(func->block_node.get(), func->block.get(), func->name_space);

	if (func->block_node->params.num == 0)
		return;

	auto node = func->block_node->params[0];
	
	// implicit print(...)?
	if (node->type != common_types._void) {
		auto n_str = parser->con.add_converter_str(node, true);
		auto f_print = tree->required_func_global("print");

		auto cmd = add_node_call(f_print, node->token_id);
		cmd->set_param(0, n_str);
		func->block_node->params[0] = cmd;
		func->block_node->type = common_types._void;
	}
	//for (auto *c: tree->owned_classes)
	for (int i=0; i<tree->owned_classes.num; i++) // array might change...
		parser->auto_implementer.implement_functions(tree->owned_classes[i]);
	//ps->show("aaaa");


	if (config.verbose)
		tree->show("parse:a");

// compile
	Compiler::compile(s.get());


	if (config.target.interpreted) {
		s->interpreter->run("--command-func--");
		return;
	}

// execute
	if (config.target.is_native) {
		typedef void void_func();
		void_func *f = (void_func*)func->address;
		if (f)
			f();
	}
}

Array<CompilerError>& Context::get_errors() {
	return last_compiler_errors;
}


const Class *_dyn_type_in_namespace(const VirtualTable *p, const Class *ns) {
	for (auto *c: weak(ns->classes)) {
		if (c->_vtable_location_target_ == p)
			return c;
		auto t = _dyn_type_in_namespace(p, c);
		if (t)
			return t;
	}
	return nullptr;
}

// TODO...namespace
const Class *Context::get_dynamic_type(const VirtualBase *p) const {
	auto *pp = get_vtable(p);
	for (auto s: public_modules) {
		if (auto t = _dyn_type_in_namespace(pp, s->tree->base_class))
			return t;
	}
	return nullptr;
}

void Context::register_package_init(const string& name, const Path& dir, std::function<void(IExporter*)> f) {
	package_inits.add({name, dir.absolute(), f});
}



void Context::clean_up() {
	global_operators.clear();
	public_modules.clear();
	internal_packages.clear();
	global_package->external->reset();
}

extern Context *_secret_lib_context_;

xfer<Context> Context::create() {
	auto c = new Context;
	c->internal_packages = _secret_lib_context_->internal_packages;
	c->type_casts = _secret_lib_context_->type_casts;
	//c->external = _secret_lib_context_->external;
	c->template_manager->copy_from(_secret_lib_context_->template_manager.get());
	c->global_operators = _secret_lib_context_->global_operators;
	return c;
}

Package* Context::_get_package_deprecated(const string& name) {
	return get_package_by_name(name, "");
}


constexpr int MAX_IMPORT_DIRECTORY_PARENTS = 5;

Package* Context::get_package_by_name(const string& name, const Path& caller) {
	// internal
	for (auto p: weak(internal_packages))
		if (p->matches(name))
			return p;

	// already loaded?
	for (auto p: weak(external_packages))
		if (p->matches(name))
			return p;

	// packages provided by host program
	for (auto& i: package_inits)
		if (i.name == name)
			if (auto p = try_load_package_dir(i.dir))
				return p;

	// installed?
	if (auto p = try_load_package_dir(packages_root() | name))
		return p;

	// fallback... parents of caller
	//  useful for editors finding not-installed packages
	for (int i=0; i<MAX_IMPORT_DIRECTORY_PARENTS; i++) {
		const auto dir = (caller.parent() | string("../").repeat(i)).canonical() | name;
		if (auto p = try_load_package_dir(dir))
			return p;
	}
	return nullptr;
}

Path Context::installation_root() const {
	return _installation_root;
}

Path Context::packages_root() const {
	return installation_root() | "packages";
}

void Context::set_installation_root(const Path &dir) {
	_installation_root = dir;
}

void* Context::get_global_symbol(const string& package, const string& name) {
	if (auto p = get_package_by_name(package, ""))
		if (p->get_global_symbol)
			return p->get_global_symbol(name);
	return nullptr;
}

string Context::type_name(const Class* c) const {
	if (c)
		return c->name;
	return "<null>";
}

Any Context::dynify(const void* p, const Class* type) const {
	return kaba::dynify(p, type);
}

void Context::unwrap_any(const Any& aa, void* var, const Class* type) const {
	return kaba::unwrap_any(aa, var, type);
}

Array<string> Context::list_keywords() const {
	return {
		Identifier::Enum,
		Identifier::Class,
		Identifier::Struct,
		Identifier::Interface,
		Identifier::Trait,
		Identifier::Func,
		Identifier::Macro,
		Identifier::Extends,
		Identifier::Use,
		Identifier::Asm,
		Identifier::Import,
		Identifier::If,
		Identifier::Else,
		Identifier::While,
		Identifier::For,
		Identifier::In,
		Identifier::Match,
		Identifier::Return,
		Identifier::Break,
		Identifier::Continue,
		Identifier::Not,
		Identifier::And,
		Identifier::Or,
		Identifier::New,
		Identifier::Delete,
		Identifier::Const,
		Identifier::Self,
		Identifier::Super,
		Identifier::Namespace,
		Identifier::Raise,
		Identifier::Try,
		Identifier::Except,
		Identifier::Pass,
		Identifier::End,
		Identifier::Let,
		Identifier::Var,
		Identifier::Lambda,
		Identifier::RawFunctionPointer,
		Identifier::TrustMe,
		Identifier::Is,
		Identifier::As};
}

Array<string> Context::list_modifiers() const {
	return {
		Identifier::Virtual,
		Identifier::Override,
		Identifier::Static,
		Identifier::Pure,
		Identifier::Mutable,
		Identifier::Selfref,
		Identifier::Ref,
		Identifier::Globalref,
		Identifier::Out,
		Identifier::Shared,
		Identifier::Owned,
		Identifier::Xfer,
		Identifier::RawPointer,
		Identifier::Future,
		Identifier::Extern
	};
}

Array<string> Context::list_special_functions() const {
	return {
		Identifier::Dyn,
		Identifier::Weak,
		Identifier::Give,
		Identifier::Len,
		Identifier::Sizeof,
		Identifier::Str,
		Identifier::Typeof,
		Identifier::Sort,
		Identifier::Filter
	};
}

Array<string> Context::list_operator_functions() const {
	return {
		Identifier::func::Init,
		Identifier::func::Delete,
		Identifier::func::DeleteOverride,
		Identifier::func::Assign,
		Identifier::func::Contains,
		Identifier::func::Str,
		Identifier::func::Repr,
		Identifier::func::Set,
		Identifier::func::Get,
		Identifier::func::Subarray,
		Identifier::func::Add,
		Identifier::func::AddAssign,
		Identifier::func::Subtract,
		Identifier::func::SubtractAssign,
		Identifier::func::Multiply,
		Identifier::func::MultiplyAssign,
		Identifier::func::Divide,
		Identifier::func::DivideAssign,
		Identifier::func::Smaller,
		Identifier::func::SmallerEqual,
		Identifier::func::Greater,
		Identifier::func::GreaterEqual,
		Identifier::func::Equal,
		Identifier::func::NotEqual,
		Identifier::func::Modulo,
		Identifier::func::Increase,
		Identifier::func::Decrease,
		Identifier::func::Exponent,
		Identifier::func::ShiftLeft,
		Identifier::func::ShiftRight,
		Identifier::func::And,
		Identifier::func::Or,
		Identifier::func::Not,
		Identifier::func::Negative,
		Identifier::func::BitAnd,
		Identifier::func::BitOr,
		Identifier::func::BitAndAssign,
		Identifier::func::BitOrAssign,
		Identifier::func::MapsTo,
		Identifier::func::Call
	};
}

void make_context_public(IExporter* _e) {
	auto e = reinterpret_cast<Exporter*>(_e);
	// restore/duplicate global state
	default_context = e->ctx;
	_secret_lib_context_ = e->secret_lib_context;
	common_types = *e->x_common_types;
}

Path guess_environment_path() {
	if (auto p = os::app::get_env("KABA_ENVIRONMENT_PATH"))
		return p.value();
	return os::app::home_directory | ".kaba";
}
}
