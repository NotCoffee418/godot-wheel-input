// Makes wheel::Motor available in Godot as the class WheelMotorDriver. Used by wheel_motor.gd.
// Talks to Godot directly, so building needs nothing besides gdextension_interface.h. That file was
// written by Godot itself: godot --dump-gdextension-interface

#include "gdextension_interface.h"
#include "wheel_motor.h"

#include <type_traits>

static_assert(sizeof(void *) == 8, "the sizes of Godot's types below are for 64 bit");

namespace {

constexpr GDExtensionVariantType NOTHING = GDEXTENSION_VARIANT_TYPE_NIL;
constexpr GDExtensionVariantType BOOL = GDEXTENSION_VARIANT_TYPE_BOOL;
constexpr GDExtensionVariantType INT = GDEXTENSION_VARIANT_TYPE_INT;
constexpr GDExtensionVariantType FLOAT = GDEXTENSION_VARIANT_TYPE_FLOAT;
constexpr int MAX_ARGUMENTS = 10;

union Value {
	int64_t i;
	double f;
	GDExtensionBool b;
};

struct Method {
	const char *name;
	GDExtensionVariantType returns;
	GDExtensionVariantType takes; // the same type for all arguments
	int argument_count;
	const char *arguments[MAX_ARGUMENTS];
	void (*run)(wheel::Motor &motor, const Value *args, Value &result);
};

const Method METHODS[] = {
	{ "open", NOTHING, INT, 3, { "vendor_id", "product_id", "window_handle" }, [](wheel::Motor &motor, const Value *args, Value &) {
		motor.open(wheel::make_directinput_backend(uint16_t(args[0].i), uint16_t(args[1].i), reinterpret_cast<void *>(args[2].i)));
	} },
	{ "close", NOTHING, NOTHING, 0, {}, [](wheel::Motor &motor, const Value *, Value &) { motor.close(); } },
	{ "feed", NOTHING, FLOAT, 10, { "center", "spring", "damper", "friction", "stiffness", "strength", "vibration", "vibration_hz", "vibration2", "vibration2_hz" }, [](wheel::Motor &motor, const Value *args, Value &) {
		wheel::Command c;
		c.center = float(args[0].f);
		c.spring = float(args[1].f);
		c.damper = float(args[2].f);
		c.friction = float(args[3].f);
		c.stiffness = float(args[4].f);
		c.strength = float(args[5].f);
		for (int i = 0; i < wheel::VIBRATIONS; i++) {
			c.vibration[i] = float(args[6 + i * 2].f);
			c.vibration_hz[i] = float(args[7 + i * 2].f);
		}
		motor.feed(c);
	} },
	{ "let_go", NOTHING, NOTHING, 0, {}, [](wheel::Motor &motor, const Value *, Value &) { motor.let_go(); } },
	{ "set_needs_focus", NOTHING, BOOL, 1, { "needs_focus" }, [](wheel::Motor &motor, const Value *args, Value &) { motor.set_needs_focus(args[0].b); } },
	{ "get_state", INT, NOTHING, 0, {}, [](wheel::Motor &motor, const Value *, Value &result) { result.i = motor.get_state(); } },
	{ "get_position", FLOAT, NOTHING, 0, {}, [](wheel::Motor &motor, const Value *, Value &result) { result.f = motor.get_position(); } },
	{ "has_position", BOOL, NOTHING, 0, {}, [](wheel::Motor &motor, const Value *, Value &result) { result.b = motor.has_position(); } },
	{ "get_force_limit", FLOAT, NOTHING, 0, {}, [](wheel::Motor &motor, const Value *, Value &result) { result.f = motor.get_force_limit(); } },
};

// Godot's functions
GDExtensionInterfaceStringNameNewWithLatin1Chars new_string_name;
GDExtensionInterfaceStringNewWithLatin1Chars new_string;
GDExtensionInterfaceClassdbConstructObject2 construct_object;
GDExtensionInterfaceObjectSetInstance set_instance;
GDExtensionInterfaceClassdbRegisterExtensionClass4 register_class;
GDExtensionInterfaceClassdbRegisterExtensionClassMethod register_method;
GDExtensionInterfaceClassdbUnregisterExtensionClass unregister_class;
GDExtensionPtrDestructor free_string_name;
GDExtensionPtrDestructor free_string;
GDExtensionVariantFromTypeConstructorFunc to_variant[FLOAT + 1];
GDExtensionTypeFromVariantConstructorFunc from_variant[FLOAT + 1];

GDExtensionClassLibraryPtr library;

struct StringName {
	void *data = nullptr;
	explicit StringName(const char *p_text) { new_string_name(&data, p_text, false); }
	~StringName() { free_string_name(&data); }
	StringName(const StringName &) = delete;
	StringName &operator=(const StringName &) = delete;
};

struct String {
	void *data = nullptr;
	explicit String(const char *p_text) { new_string(&data, p_text); }
	~String() { free_string(&data); }
	String(const String &) = delete;
	String &operator=(const String &) = delete;
};

constexpr const char *CLASS_NAME = "WheelMotorDriver";

GDExtensionObjectPtr create_instance(void *, GDExtensionBool) {
	const StringName parent("RefCounted"), name(CLASS_NAME);
	const GDExtensionObjectPtr object = construct_object(&parent.data);
	set_instance(object, &name.data, new wheel::Motor());
	return object;
}

void free_instance(void *, GDExtensionClassInstancePtr p_instance) {
	delete static_cast<wheel::Motor *>(p_instance);
}

void call(void *p_method, GDExtensionClassInstancePtr p_instance, const GDExtensionConstVariantPtr *p_args, GDExtensionInt p_count, GDExtensionVariantPtr r_return, GDExtensionCallError *r_error) {
	const Method &method = *static_cast<const Method *>(p_method);
	r_error->error = GDEXTENSION_CALL_OK;
	if (!p_instance) {
		r_error->error = GDEXTENSION_CALL_ERROR_INSTANCE_IS_NULL;
		return;
	}
	if (p_count != method.argument_count) {
		r_error->error = p_count < method.argument_count ? GDEXTENSION_CALL_ERROR_TOO_FEW_ARGUMENTS : GDEXTENSION_CALL_ERROR_TOO_MANY_ARGUMENTS;
		r_error->expected = method.argument_count;
		return;
	}
	Value args[MAX_ARGUMENTS] = {}, result = {};
	for (int i = 0; i < method.argument_count; i++) {
		from_variant[method.takes](&args[i], const_cast<GDExtensionVariantPtr>(p_args[i]));
	}
	method.run(*static_cast<wheel::Motor *>(p_instance), args, result);
	if (method.returns != NOTHING) {
		to_variant[method.returns](r_return, &result);
	}
}

// The faster way Godot calls a method when it knows all types beforehand.
void call_typed(void *p_method, GDExtensionClassInstancePtr p_instance, const GDExtensionConstTypePtr *p_args, GDExtensionTypePtr r_return) {
	const Method &method = *static_cast<const Method *>(p_method);
	Value args[MAX_ARGUMENTS] = {}, result = {};
	for (int i = 0; i < method.argument_count; i++) {
		if (method.takes == BOOL) {
			args[i].b = *static_cast<const GDExtensionBool *>(p_args[i]);
		} else {
			args[i] = *static_cast<const Value *>(p_args[i]); // int and float are as big as a Value
		}
	}
	method.run(*static_cast<wheel::Motor *>(p_instance), args, result);
	if (method.returns == BOOL) {
		*static_cast<GDExtensionBool *>(r_return) = result.b;
	} else if (method.returns != NOTHING) {
		*static_cast<Value *>(r_return) = result;
	}
}

void initialize(void *, GDExtensionInitializationLevel p_level) {
	if (p_level != GDEXTENSION_INITIALIZATION_SCENE) {
		return;
	}
	StringName class_name(CLASS_NAME), parent("RefCounted"), empty_name("");
	String empty("");

	GDExtensionClassCreationInfo4 info = {};
	// Only wheel_motor.gd uses this class. Exposed, it also crashes Godot 4.8 when closing after the first import.
	info.is_exposed = false;
	info.create_instance_func = create_instance;
	info.free_instance_func = free_instance;
	register_class(library, &class_name.data, &parent.data, &info);

	for (const Method &method : METHODS) {
		const auto property = [&](GDExtensionVariantType p_type, StringName &p_name) {
			GDExtensionPropertyInfo p = {};
			p.type = p_type;
			p.name = &p_name.data;
			p.class_name = &empty_name.data;
			p.hint_string = &empty.data;
			p.usage = 6; // PROPERTY_USAGE_DEFAULT
			return p;
		};
		StringName method_name(method.name);
		void *argument_names[MAX_ARGUMENTS] = {};
		GDExtensionPropertyInfo arguments[MAX_ARGUMENTS] = {};
		GDExtensionClassMethodArgumentMetadata metadata[MAX_ARGUMENTS] = {};
		for (int i = 0; i < method.argument_count; i++) {
			arguments[i] = property(method.takes, empty_name);
			new_string_name(&argument_names[i], method.arguments[i], false);
			arguments[i].name = &argument_names[i];
		}
		GDExtensionPropertyInfo result = property(method.returns, empty_name);

		GDExtensionClassMethodInfo m = {};
		m.name = &method_name.data;
		m.method_userdata = const_cast<Method *>(&method);
		m.call_func = call;
		m.ptrcall_func = call_typed;
		m.method_flags = GDEXTENSION_METHOD_FLAGS_DEFAULT;
		m.has_return_value = method.returns != NOTHING;
		m.return_value_info = &result;
		m.argument_count = uint32_t(method.argument_count);
		m.arguments_info = arguments;
		m.arguments_metadata = metadata;
		register_method(library, &class_name.data, &m);
		for (int i = 0; i < method.argument_count; i++) {
			free_string_name(&argument_names[i]);
		}
	}
}

void deinitialize(void *, GDExtensionInitializationLevel p_level) {
	if (p_level == GDEXTENSION_INITIALIZATION_SCENE) {
		const StringName class_name(CLASS_NAME);
		unregister_class(library, &class_name.data);
	}
}

} // namespace

extern "C" __declspec(dllexport) GDExtensionBool wheel_motor_init(GDExtensionInterfaceGetProcAddress p_get, GDExtensionClassLibraryPtr p_library, GDExtensionInitialization *r_initialization) {
	bool complete = true;
	const auto load = [&](auto &r_function, const char *p_name) {
		r_function = reinterpret_cast<std::remove_reference_t<decltype(r_function)>>(p_get(p_name));
		complete = complete && r_function;
	};
	GDExtensionInterfaceVariantGetPtrDestructor get_destructor;
	GDExtensionInterfaceGetVariantFromTypeConstructor get_to_variant;
	GDExtensionInterfaceGetVariantToTypeConstructor get_from_variant;
	load(get_destructor, "variant_get_ptr_destructor");
	load(get_to_variant, "get_variant_from_type_constructor");
	load(get_from_variant, "get_variant_to_type_constructor");
	load(new_string_name, "string_name_new_with_latin1_chars");
	load(new_string, "string_new_with_latin1_chars");
	load(construct_object, "classdb_construct_object2");
	load(set_instance, "object_set_instance");
	load(register_class, "classdb_register_extension_class4");
	load(register_method, "classdb_register_extension_class_method");
	load(unregister_class, "classdb_unregister_extension_class");
	if (!complete) {
		return false; // this version of Godot is too old, or too new
	}
	free_string_name = get_destructor(GDEXTENSION_VARIANT_TYPE_STRING_NAME);
	free_string = get_destructor(GDEXTENSION_VARIANT_TYPE_STRING);
	for (const GDExtensionVariantType type : { BOOL, INT, FLOAT }) {
		to_variant[type] = get_to_variant(type);
		from_variant[type] = get_from_variant(type);
	}
	library = p_library;
	r_initialization->minimum_initialization_level = GDEXTENSION_INITIALIZATION_SCENE;
	r_initialization->userdata = nullptr;
	r_initialization->initialize = initialize;
	r_initialization->deinitialize = deinitialize;
	return true;
}
