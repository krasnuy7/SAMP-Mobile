#pragma once

#include <list>
#include <jni.h>

class KeyboardInput : public Widget
{
public:
	KeyboardInput();

	virtual void performLayout() override;

	void clear() { m_input.clear(); m_caption.clear(); }

	// b581: вход клавиатуры хранится в UTF-8 (раньше — CP1251). Так арабские и
	// персидские клавиши (2 байта UTF-8) живут в одной строке с кириллицей.
	void addCharToInput(const std::string& utf8);
	void addCp1251Char(char value);
	void popCharFromInput();

	void setInputString(const std::string& string) { m_input = string; m_caption = string; }
	const std::string& inputString() const { return m_input; }

	virtual void draw(ImGuiRenderer* rendderer) override;

private:
	Button* m_buttonNext;
	Button* m_buttonPrev;
	Button* m_buttonTub;
	std::string m_caption;
	std::string m_input;
};

class KeyboardLayout : public Layout
{
protected:
	enum class ExtendedKey
	{
		NONE,
		SHIFT_ON,
		SHIFT_OFF,
		BACKSPACE,
		LANG,
		SPACE,
		SEND
	};

public:
	enum class Type
	{
		ENG_LOWER,
		ENG_UPPER,
		UA_LOWER,
		UA_UPPER,
		RU_LOWER,
		RU_UPPER,
		AR,          // b581: арабская раскладка (без регистра)
		FA,          // b581: персидская раскладка (без регистра)
		NUM
	};

	enum class KeyCase
	{
		UPPER,
		LOWER
	};

	class Row : public Layout
	{
	public:
		Row();

		class Key : public Button
		{
		public:
			Key(const std::string& caption, char value);
			Key(const std::string& caption, const std::string& utf8Value);
			Key(ExtendedKey extended_key);

			virtual void draw(ImGuiRenderer* renderer) override;
			virtual void touchPopEvent() override;

			char value() const { return m_value; }
			void setLangMode(bool isEngMode) { m_isEngMode = isEngMode; }

		private:
			ExtendedKey m_extendedKey;
			char m_value;
			std::string m_utf8Value;   // b581: непусто — клавиша шлёт готовый UTF-8
			bool m_isEngMode = true;
		};

		KeyboardLayout::Row::Key* addKey(const std::string& caption, char value);
		KeyboardLayout::Row::Key* addKey(const std::string& caption, const std::string& utf8Value);
		KeyboardLayout::Row::Key* addKey(ExtendedKey extended_key);
	};

	KeyboardLayout();

	virtual void performLayout() override;

protected:
	Row* m_rows[5];
};

class KeyboardLayoutLowerENG : public KeyboardLayout
{
public:
	KeyboardLayoutLowerENG();
	virtual void performLayout() override;
};

class KeyboardLayoutUpperENG : public KeyboardLayout
{
public:
	KeyboardLayoutUpperENG();
	virtual void performLayout() override;
};

class KeyboardLayoutLowerUA : public KeyboardLayout
{
public:
	KeyboardLayoutLowerUA();
	virtual void performLayout() override;
};

class KeyboardLayoutUpperUA : public KeyboardLayout
{
public:
	KeyboardLayoutUpperUA();
	virtual void performLayout() override;
};

class KeyboardLayoutLowerRU : public KeyboardLayout
{
public:
	KeyboardLayoutLowerRU();
	virtual void performLayout() override;
};

class KeyboardLayoutUpperRU : public KeyboardLayout
{
public:
	KeyboardLayoutUpperRU();
	virtual void performLayout() override;
};

class KeyboardLayoutAR : public KeyboardLayout
{
public:
	KeyboardLayoutAR();
	virtual void performLayout() override;
};

class KeyboardLayoutFA : public KeyboardLayout
{
public:
	KeyboardLayoutFA();
	virtual void performLayout() override;
};

class KeyboardLayoutNUM : public KeyboardLayout
{
public:
	KeyboardLayoutNUM();
	virtual void performLayout() override;
};

#define KEYBOARD_MAX_HISTORY_MESSAGES	10
class KeyboardHistory
{
public:
	KeyboardHistory();
	void add(const std::string& message);

	void reset();
	const std::string next();
	const std::string prev();

private:
	std::vector<std::string> m_vMessages;
	int m_index;
	int m_count;
};

class Keyboard : public Widget
{
public:
	Keyboard();

	void show(Widget* caller);
	void hide();
	void send();

	virtual void performLayout() override;
	virtual void draw(ImGuiRenderer* renderer) override;
	KeyboardInput* input() const { return m_input; }
	KeyboardHistory* history() const { return m_history; }
	void setActiveLayout(KeyboardLayout::Type type);
	void changeCase(KeyboardLayout::KeyCase key_case);
	void toggleLang();

	void activateEvent(bool active) override;

private:
	KeyboardLayout* m_activeLayout;
	KeyboardLayout::Type m_activeLayoutType;

	KeyboardInput* m_input;
	KeyboardLayoutLowerENG* m_layoutLowerENG;
	KeyboardLayoutUpperENG* m_layoutUpperENG;
	KeyboardLayoutLowerUA* m_layoutLowerUA;
	KeyboardLayoutUpperUA* m_layoutUpperUA;
	KeyboardLayoutLowerRU* m_layoutLowerRU;
	KeyboardLayoutUpperRU* m_layoutUpperRU;
	KeyboardLayoutAR* m_layoutAR;
	KeyboardLayoutFA* m_layoutFA;
	KeyboardLayoutNUM* m_layoutNUM;
	Widget* m_caller;

	KeyboardHistory* m_history;
	bool m_isEngMode;
};