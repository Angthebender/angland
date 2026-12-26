#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "scene/context.hpp"

/// @brief Single-line text input built from scene nodes; takes keyboard focus when started or clicked.
class TextField {
public:
	/// @brief Look and behavior of a field.
	struct Desc {
		FontHandle       font_{};
		std::string_view placeholder_; // shown while the field is empty
		std::string_view text_{};      // what it starts with
		float            width_{};
		float            radius_{14.f};
		bool             is_password_{};                       // shows dots and an eye; the renderer gets the text only while that is open
		size_t           max_length_{128};                     // bytes
		void (*          on_submit_)(std::string_view text){}; // Enter; may stop the field
		void (*          on_change_)(){};                      // the text is another one
		void (*          on_cancel_)(){};                      // Escape; may stop the field
		void (*          on_tab_)(){};                         // Tab, in either direction
		bool (*          on_key_)(const Object::KeyEvent& e){}; // gets every key first; true if it took it, but it may not stop the field
	};

	static constexpr float k_height{40.f};

	TextField() = default;

	/// @brief Fields are pinned; their nodes hold callbacks bound to them.
	TextField(const TextField&) = delete;

	/// @brief Fields are pinned; their nodes hold callbacks bound to them.
	TextField& operator=(const TextField&) = delete;

	/// @brief Wipes the text; destroys no nodes, as the scene may already be gone.
	~TextField();

	/// @brief Appends an empty field to `parent` and focuses it, replacing the one started before.
	void start(Object::Context& ctx, Object::Handle parent, const Desc& desc);

	/// @brief Destroys the nodes, then wipes and frees the text. Does nothing if not started.
	void stop();

	/// @brief Sends the keys here.
	void focus();

	/// @brief Replaces the text and tells on_change_.
	void set_text(std::string_view text);

	/// @brief Shows something in grey behind the text that is not part of it.
	void set_hint(std::string_view hint);

	/// @brief Marks the whole text, so that the next key replaces it.
	void select_all();

	[[nodiscard]] bool is_focused() const;

	[[nodiscard]] bool is_started() const { return ctx_ != nullptr; }

	/// @brief Returns the current text; valid until the next key or stop().
	[[nodiscard]] std::string_view get_text() const { return text_; }

private:
	bool on_key(const Object::KeyEvent& e);

	void on_click(const Object::Event& e);

	void on_eye(const Object::Event& e);

	bool erase_selection();

	void drop_revealed();

	void insert(std::string_view s);

	void erase(size_t from, size_t to);

	void refresh();

	float refresh_dots();

	float refresh_text();

	void wipe();

	Object::Context*            ctx_{};
	Desc                        desc_{};
	std::string                 text_{};
	size_t                      caret_{}; // byte offset, always at the start of a character
	Object::Handle              box_{}, view_{}, line_{}, label_{}, placeholder_{}, caret_node_{};
	Object::Handle              selection_{}, eye_{}, hint_{};
	std::vector<Object::Handle> dots_{};
	bool                        is_selected_{};
	bool                        is_revealed_{};

	static inline TextField* focused_{}; // the one that was focused last and is still there
};
