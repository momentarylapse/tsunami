/*
 * Context.h
 *
 *  Created on: Nov 15, 2022
 *      Author: michi
 */

#pragma once

#include "../base/base.h"
#include "../base/pointer.h"
#include "../os/path.h"
#include "asm/asm.h"
#include "../kapi/kapi.h"
#include <functional>

namespace kaba {

class Module;
struct Function;
struct Class;
struct TypeCast;
struct Operator;
class TemplateManager;
struct ExternalLinkData;
class Exporter;
class IExporter;

class Exception : public Asm::Exception {
public:
	Exception(const string &message, const string &expression, int line, int column, int offset, Module *s);
	Exception(const Asm::Exception &e, Module *s, Function *f);
	Exception(const Exception& e);
	string message() const override;
	//Module *module;
	Path filename;

	owned<Exception> parent;
};

struct ErrorLocation {
	string expression;
	Path filename;
	int offset, line, column;
};

struct CompilerError {
	string message;
	Array<ErrorLocation> locations;
};

struct Package : Sharable<base::Empty> {
	Package(const string& name, const string& version, const Path& directory, Context* ctx);
	Context* context;
	string base_name; // "hui"
	string name; // "hui@gtk"
	string version;
	Path directory;
	Path directory_dynamic;
	bool is_installed;
	bool is_internal;
	owned<ExternalLinkData> external;
	shared<Module> main_module;
	bool auto_import = false;
	std::function<void*(const string&)> get_global_symbol;

	bool matches(const string& name) const;
	Path default_directory(Context* ctx) const;

	base::result<shared<Module>> load_module(const Path& filename, CompilerFlags flags=CompilerFlags::None);
	base::result<shared<Module>> create_module_for_source(const string& source, const Path& filename, CompilerFlags flags=CompilerFlags::None);
	shared<Module> create_empty_module(const Path& filename);
};

struct Context : IContext {
	Array<TypeCast> type_casts;
	owned<TemplateManager> template_manager;
	owned<Package> global_package;
	shared_array<Module> created_modules;

	shared_array<Operator> global_operators;

	Path _installation_root;

	struct PackageInit {
		string name;
		Path dir;
		std::function<void(IExporter*)> f;
	};
	Array<PackageInit> package_inits;
	void register_package_init(const string& name, const Path& dir, std::function<void(IExporter*)> f) override;

	Context();
	~Context() override;

	void clean_up() override;


	base::result<shared<Module>> load_module(const Path &filename, CompilerFlags flags=CompilerFlags::None) override;
	base::result<shared<Module>> create_module_for_source(const string &source, const Path &filename, CompilerFlags flags=CompilerFlags::None) override;
	shared<Module> _load_module_throw(const Path& filename, bool just_analyse) override;
	shared<Module> _create_module_for_source_throw(const string& source, const Path& filename, bool just_analyse) override;
	shared<Module> create_empty_module(const Path& filename);
	//void remove_module(Module *s);
	Array<CompilerError>& get_errors() override;

	Array<string> additional_import_packages;

	base::result_void execute_single_command(const string& cmd) override;
	void _execute_single_command_throw(const string& cmd) override;
	xfer<Context> create_new_context() const override;

	const Class* get_dynamic_type(const VirtualBase* p) const override;

	// internal or already loaded
	Package* _get_package_deprecated(const string& name) override;
	Package* get_package_by_name(const string& name, const Path& caller) override;
	Package* get_package_for(const Path& path) override;
	Package* load_package_for(const Path& path);
	Package* try_load_package_dir(const Path& dir);

	string type_name(const Class* c) const override;
	Any dynify(const void* p, const Class* type) const override;
	void unwrap_any(const Any &aa, void *var, const Class *type) const override;

	Array<string> list_keywords() const override;
	Array<string> list_modifiers() const override;
	Array<string> list_special_functions() const override;
	Array<string> list_operator_functions() const override;

	static xfer<Context> create();
	Path installation_root() const override;
	Path packages_root() const override;
	void set_installation_root(const Path& dir) override;

	void* get_global_symbol(const string& package, const string& name) override;

	Array<CompilerError> last_compiler_errors;
};

void make_context_public(IExporter* e);
Path guess_environment_path();

}
