#include "main.h"
#include "gui/gui.h"
#include "game/game.h"
#include "log.h"
#include "settings.h"
#include "java/jniutil.h"

extern CGame* pGame;
extern UI* pUI;
extern CSettings* pSettings;
extern CJavaWrapper* pJavaWrapper;

Keyboard::Keyboard()
{
    m_input = new KeyboardInput();
    this->addChild(m_input);

    m_layoutLowerENG = new KeyboardLayoutLowerENG();
    this->addChild(m_layoutLowerENG);
    m_layoutLowerENG->setPadding(0.0f);
    m_layoutLowerENG->setSpacing(0.0f);
    m_layoutLowerENG->setVisible(false);

    m_layoutUpperENG = new KeyboardLayoutUpperENG();
    this->addChild(m_layoutUpperENG);
    m_layoutUpperENG->setPadding(0.0f);
    m_layoutUpperENG->setSpacing(0.0f);
    m_layoutUpperENG->setVisible(false);

    m_layoutLowerUA = new KeyboardLayoutLowerUA();
    this->addChild(m_layoutLowerUA);
    m_layoutLowerUA->setPadding(0.0f);
    m_layoutLowerUA->setSpacing(0.0f);
    m_layoutLowerUA->setVisible(false);

    m_layoutUpperUA = new KeyboardLayoutUpperUA();
    this->addChild(m_layoutUpperUA);
    m_layoutUpperUA->setPadding(0.0f);
    m_layoutUpperUA->setSpacing(0.0f);
    m_layoutUpperUA->setVisible(false);

    m_layoutLowerRU = new KeyboardLayoutLowerRU();
    this->addChild(m_layoutLowerRU);
    m_layoutLowerRU->setPadding(0.0f);
    m_layoutLowerRU->setSpacing(0.0f);
    m_layoutLowerRU->setVisible(false);

    m_layoutUpperRU = new KeyboardLayoutUpperRU();
    this->addChild(m_layoutUpperRU);
    m_layoutUpperRU->setPadding(0.0f);
    m_layoutUpperRU->setSpacing(0.0f);
    m_layoutUpperRU->setVisible(false);

    // b581: арабская и персидская раскладки (регистра нет — только "нижняя")
    m_layoutAR = new KeyboardLayoutAR();
    this->addChild(m_layoutAR);
    m_layoutAR->setPadding(0.0f);
    m_layoutAR->setSpacing(0.0f);
    m_layoutAR->setVisible(false);

    m_layoutFA = new KeyboardLayoutFA();
    this->addChild(m_layoutFA);
    m_layoutFA->setPadding(0.0f);
    m_layoutFA->setSpacing(0.0f);
    m_layoutFA->setVisible(false);

    m_layoutNUM = new KeyboardLayoutNUM();
    this->addChild(m_layoutNUM);
    m_layoutNUM->setPadding(0.0f);
    m_layoutNUM->setSpacing(0.0f);
    m_layoutNUM->setVisible(false);

    m_activeLayout = m_layoutLowerENG;
    m_activeLayoutType = KeyboardLayout::Type::ENG_LOWER;
    m_activeLayout->setVisible(true);
    m_isEngMode = true;

    m_history = new KeyboardHistory();
}

void Keyboard::performLayout()
{
    m_input->setFixedSize(ImVec2(width(), UISettings::keyboardRowHeight()));
    m_input->setPosition(ImVec2(0.0f, 0.0f));

    m_layoutLowerENG->setFixedSize(ImVec2(width(), height() - m_input->height()+50.0f));
    m_layoutLowerENG->setPosition(ImVec2(0.0f, UISettings::keyboardRowHeight()));
    m_layoutUpperENG->setFixedSize(ImVec2(width(), height() - m_input->height()+50.0f));
    m_layoutUpperENG->setPosition(ImVec2(0.0f, UISettings::keyboardRowHeight()));

    m_layoutLowerUA->setFixedSize(ImVec2(width(), height() - m_input->height()+50.0f));
    m_layoutLowerUA->setPosition(ImVec2(0.0f, UISettings::keyboardRowHeight()));
    m_layoutUpperUA->setFixedSize(ImVec2(width(), height() - m_input->height()+50.0f));
    m_layoutUpperUA->setPosition(ImVec2(0.0f, UISettings::keyboardRowHeight()));

    m_layoutLowerRU->setFixedSize(ImVec2(width(), height() - m_input->height()+50.0f));
    m_layoutLowerRU->setPosition(ImVec2(0.0f, UISettings::keyboardRowHeight()));
    m_layoutUpperRU->setFixedSize(ImVec2(width(), height() - m_input->height()+50.0f));
    m_layoutUpperRU->setPosition(ImVec2(0.0f, UISettings::keyboardRowHeight()));

    m_layoutNUM->setFixedSize(ImVec2(width(), height() - m_input->height()+50.0f));
    m_layoutNUM->setPosition(ImVec2(0.0f, UISettings::keyboardRowHeight()));

    Widget::performLayout();
}

void Keyboard::draw(ImGuiRenderer* renderer)
{
    renderer->drawRect(absolutePosition(), absolutePosition() + size(), UISettings::keyboardBackgroundColor(), true);
    Widget::draw(renderer);
}

void Keyboard::setActiveLayout(KeyboardLayout::Type type)
{
    m_activeLayout->setVisible(false);

    switch (type)
    {
        case KeyboardLayout::Type::ENG_LOWER:
            m_layoutLowerENG->setVisible(true);
            m_activeLayout = m_layoutLowerENG;
            break;

        case KeyboardLayout::Type::ENG_UPPER:
            m_layoutUpperENG->setVisible(true);
            m_activeLayout = m_layoutUpperENG;
            break;

        case KeyboardLayout::Type::UA_LOWER:
            m_layoutLowerUA->setVisible(true);
            m_activeLayout = m_layoutLowerUA;
            break;

        case KeyboardLayout::Type::UA_UPPER:
            m_layoutUpperUA->setVisible(true);
            m_activeLayout = m_layoutUpperUA;
            break;

        case KeyboardLayout::Type::RU_LOWER:
            m_layoutLowerRU->setVisible(true);
            m_activeLayout = m_layoutLowerRU;
            break;

        case KeyboardLayout::Type::RU_UPPER:
            m_layoutUpperRU->setVisible(true);
            m_activeLayout = m_layoutUpperRU;
            break;

        case KeyboardLayout::Type::AR:
            m_layoutAR->setVisible(true);
            m_activeLayout = m_layoutAR;
            break;

        case KeyboardLayout::Type::FA:
            m_layoutFA->setVisible(true);
            m_activeLayout = m_layoutFA;
            break;

        case KeyboardLayout::Type::NUM:
            m_layoutNUM->setVisible(true);
            m_activeLayout = m_layoutNUM;
            break;
    }

    m_activeLayoutType = type;
}

void Keyboard::changeCase(KeyboardLayout::KeyCase key_case)
{
    switch (key_case)
    {
        case KeyboardLayout::KeyCase::LOWER:
            if (m_activeLayoutType == KeyboardLayout::Type::ENG_UPPER) setActiveLayout(KeyboardLayout::Type::ENG_LOWER);
            else if (m_activeLayoutType == KeyboardLayout::Type::UA_UPPER) setActiveLayout(KeyboardLayout::Type::UA_LOWER);
            else if (m_activeLayoutType == KeyboardLayout::Type::RU_UPPER) setActiveLayout(KeyboardLayout::Type::RU_LOWER);
            break;

        case KeyboardLayout::KeyCase::UPPER:
            if (m_activeLayoutType == KeyboardLayout::Type::ENG_LOWER) setActiveLayout(KeyboardLayout::Type::ENG_UPPER);
            else if (m_activeLayoutType == KeyboardLayout::Type::UA_LOWER) setActiveLayout(KeyboardLayout::Type::UA_UPPER);
            else if (m_activeLayoutType == KeyboardLayout::Type::RU_LOWER) setActiveLayout(KeyboardLayout::Type::RU_UPPER);
            break;
    }
}

void Keyboard::toggleLang()
{
    // b571: дополнительная раскладка из settings.ini [gui] keyboardlang:
    // none — только английская, ua — украинская. Английская есть всегда.
    // (португальская = латиница, отдельной раскладки нет — cp1251 без ç/ã/õ)
    // b581: ar — арабская, fa — персидская (шлют UTF-8, сервер должен понимать).
    const std::string lang = pSettings ? pSettings->Get().szKeyboardLang : std::string("none");
    const bool ua = (lang == "ua");
    const bool ru = (lang == "ru");
    const bool ar = (lang == "ar");
    const bool fa = (lang == "fa");

    switch (m_activeLayoutType)
    {
        case KeyboardLayout::Type::NUM:
            setActiveLayout(KeyboardLayout::Type::ENG_LOWER);
            break;

        case KeyboardLayout::Type::ENG_LOWER:
        case KeyboardLayout::Type::ENG_UPPER:
            if (ar)
                setActiveLayout(KeyboardLayout::Type::AR);
            else if (fa)
                setActiveLayout(KeyboardLayout::Type::FA);
            else if (ua)
                setActiveLayout(KeyboardLayout::Type::UA_LOWER);
            else if (ru)
                setActiveLayout(KeyboardLayout::Type::RU_LOWER);
            else
                setActiveLayout(KeyboardLayout::Type::NUM);
            break;

        case KeyboardLayout::Type::UA_LOWER:
        case KeyboardLayout::Type::UA_UPPER:
        case KeyboardLayout::Type::RU_LOWER:
        case KeyboardLayout::Type::RU_UPPER:
        case KeyboardLayout::Type::AR:
        case KeyboardLayout::Type::FA:
            setActiveLayout(KeyboardLayout::Type::NUM);
            break;
    }
}

void Keyboard::show(Widget* caller)
{
    m_history->reset();
    m_input->clear();
    this->setVisible(true);
    pGame->EnableGameInput(false);
    m_caller = caller;
}

void Keyboard::hide()
{
    this->setVisible(false);
    pGame->EnableGameInput(true);
    m_caller = nullptr;
}

void Keyboard::send()
{
    const std::string input = this->input()->inputString();

    m_history->add(input);
    if (m_caller) m_caller->keyboardEvent(input);
    this->hide();
}

void Keyboard::activateEvent(bool active)
{
    if (active == false) this->hide();
}

KeyboardInput::KeyboardInput()
{
    m_buttonTub = new Button("/", UISettings::fontSize());
    this->addChild(m_buttonTub);
    m_buttonPrev = new Button("<<", UISettings::fontSize());
    this->addChild(m_buttonPrev);
    m_buttonNext = new Button(">>", UISettings::fontSize());
    this->addChild(m_buttonNext);

    m_buttonPrev->setCallback([]()
                              {
                                  std::string text = pUI->keyboard()->history()->prev();
                                  pUI->keyboard()->input()->setInputString(text);
                              }
    );

    m_buttonNext->setCallback([]()
                              {
                                  std::string text = pUI->keyboard()->history()->next();
                                  pUI->keyboard()->input()->setInputString(text);
                              }
    );

    m_buttonTub->setCallback([]()
                             {
                                 pUI->keyboard()->input()->setInputString("/");
                             }
    );

    m_buttonPrev->setVisible(true);
    m_buttonNext->setVisible(true);
    m_buttonTub->setVisible(true);
}

void KeyboardInput::performLayout()
{
    Widget::performLayout();

    m_buttonTub->setPosition(
            ImVec2(width() - (m_buttonTub->width() + UISettings::padding() + m_buttonPrev->width()*2.3 + UISettings::padding()),
                   (height() - m_buttonTub->height()) / 2));
    m_buttonPrev->setPosition(
            ImVec2(width() - (m_buttonPrev->width() + UISettings::padding() + m_buttonNext->width() + UISettings::padding()),
                   (height() - m_buttonPrev->height()) / 2));
    m_buttonNext->setPosition(
            ImVec2(width() - (m_buttonNext->width() + UISettings::padding()),
                   (height() - m_buttonNext->height()) / 2));
}

void KeyboardInput::addCharToInput(const std::string& utf8)
{
    m_input += utf8;
    m_caption = m_input;
}

// b581: клавиша cp1251-раскладки — байт переводим в UTF-8 и кладём в общий буфер
void KeyboardInput::addCp1251Char(char value)
{
    addCharToInput(Encoding::cp2utf(std::string(1, value)));
}

void KeyboardInput::popCharFromInput()
{
    if (m_input.empty()) return;

    // b581: удаляем ЦЕЛЫЙ символ UTF-8, а не один байт (арабская буква — 2 байта)
    size_t i = m_input.size() - 1;
    while (i > 0 && ((unsigned char)m_input[i] & 0xC0) == 0x80) --i;
    m_input.erase(i);
    m_caption = m_input;
}

void KeyboardInput::draw(ImGuiRenderer* renderer)
{
    float divLinePosY = (absolutePosition().y + size().y) - UISettings::outlineSize();
    float font_sz = UISettings::fontSize();

    renderer->drawText(absolutePosition() + ImVec2(UISettings::padding(), (height() - font_sz) / 2),
                       ImColor(1.0f, 1.0f, 1.0f), m_caption, false, font_sz);

    renderer->drawLine(
            ImVec2(absolutePosition().x, divLinePosY),
            ImVec2(absolutePosition().x + size().x, divLinePosY),
            ImColor(0x5D, 0x87, 0xFF), UISettings::outlineSize()
    );

    Widget::draw(renderer);
}

KeyboardLayout::KeyboardLayout()
        : Layout(Orientation::VERTICAL)
{
    for (int i = 0; i < 5; i++)
    {
        m_rows[i] = new Row();
        this->addChild(m_rows[i]);
    }
}

void KeyboardLayout::performLayout()
{
    Layout::performLayout();
}

KeyboardLayout::Row::Row()
        : Layout(Orientation::HORIZONTAL)
{

}

KeyboardLayout::Row::Key* KeyboardLayout::Row::addKey(const std::string& caption, char value)
{
    Key* key = new Key(caption, value);
    this->addChild(key);
    return key;
}

KeyboardLayout::Row::Key* KeyboardLayout::Row::addKey(const std::string& caption, const std::string& utf8Value)
{
    Key* key = new Key(caption, utf8Value);
    this->addChild(key);
    return key;
}

KeyboardLayout::Row::Key* KeyboardLayout::Row::addKey(ExtendedKey extended_key)
{
    Key* key = new Key(extended_key);
    this->addChild(key);
    return key;
}

KeyboardLayout::Row::Key::Key(const std::string& caption, char value)
        : Button(caption)
{
    m_extendedKey = ExtendedKey::NONE;
    m_value = value;
}

// b581: клавиша арабской/персидской раскладки — значение готовой строкой UTF-8
KeyboardLayout::Row::Key::Key(const std::string& caption, const std::string& utf8Value)
        : Button(caption)
{
    m_extendedKey = ExtendedKey::NONE;
    m_value = 0;
    m_utf8Value = utf8Value;
}

KeyboardLayout::Row::Key::Key(ExtendedKey extended_key)
        : Button("")
{
    m_value = 0;
    switch (extended_key)
    {
        case ExtendedKey::LANG:
            this->setCaption(std::string("lang"));
            break;
        default:
            break;
    }
    m_extendedKey = extended_key;
}

void KeyboardLayout::Row::Key::draw(ImGuiRenderer* renderer)
{
    if (focused()) renderer->drawRect(absolutePosition(), absolutePosition() + size(), ImColor(0x5D, 0x87, 0xFF), true);

    switch (m_extendedKey)
    {
        case ExtendedKey::SHIFT_ON:
            renderer->drawTriangle(
                    ImVec2(absolutePosition().x + width() * 0.37f, absolutePosition().y + height() * 0.50f),
                    ImVec2(absolutePosition().x + width() * 0.50f, absolutePosition().y + height() * 0.25f),
                    ImVec2(absolutePosition().x + width() * 0.63f, absolutePosition().y + height() * 0.50f),
                    ImColor(1.0f, 1.0f, 1.0f), true
            );
            renderer->drawRect(
                    ImVec2(absolutePosition().x + width() * 0.44f, absolutePosition().y + height() * 0.50f - 1),
                    ImVec2(absolutePosition().x + width() * 0.56f, absolutePosition().y + height() * 0.68f),
                    ImColor(1.0f, 1.0f, 1.0f), true
            );
            break;

        case ExtendedKey::SHIFT_OFF:
            renderer->drawTriangle(
                    ImVec2(absolutePosition().x + width() * 0.37f, absolutePosition().y + height() * 0.50f),
                    ImVec2(absolutePosition().x + width() * 0.50f, absolutePosition().y + height() * 0.25f),
                    ImVec2(absolutePosition().x + width() * 0.63f, absolutePosition().y + height() * 0.50f),
                    ImColor(0x5D, 0x87, 0xFF), true
            );
            renderer->drawRect(
                    ImVec2(absolutePosition().x + width() * 0.44f, absolutePosition().y + height() * 0.50f - 1),
                    ImVec2(absolutePosition().x + width() * 0.56f, absolutePosition().y + height() * 0.68f),
                    ImColor(0x5D, 0x87, 0xFF), true
            );
            break;

        case ExtendedKey::BACKSPACE:
        {
            static ImVec2 points[5];
            points[0] = ImVec2(absolutePosition().x + width() * 0.35f, absolutePosition().y + height() * 0.50f);
            points[1] = ImVec2(absolutePosition().x + width() * 0.45f, absolutePosition().y + height() * 0.25f);
            points[2] = ImVec2(absolutePosition().x + width() * 0.65f, absolutePosition().y + height() * 0.25f);
            points[3] = ImVec2(absolutePosition().x + width() * 0.65f, absolutePosition().y + height() * 0.65f);
            points[4] = ImVec2(absolutePosition().x + width() * 0.45f, absolutePosition().y + height() * 0.65f);
            renderer->drawConvexPolyFilled(points, 5, ImColor(1.0f, 1.0f, 1.0f));
            break;
        }

        case ExtendedKey::SPACE:
            renderer->drawRect(
                    ImVec2(absolutePosition().x + width() * 0.07f, absolutePosition().y + height() * 0.35f),
                    ImVec2(absolutePosition().x + width() * 0.93f, absolutePosition().y + height() * 0.65f),
                    ImColor(1.0f, 1.0f, 1.0f), true
            );
            break;

        case ExtendedKey::SEND:
            renderer->drawTriangle(
                    ImVec2(absolutePosition().x + width() * 0.3f, absolutePosition().y + height() * 0.25f),
                    ImVec2(absolutePosition().x + width() * 0.3f, absolutePosition().y + height() * 0.75f),
                    ImVec2(absolutePosition().x + width() * 0.7f, absolutePosition().y + height() * 0.50f),
                    ImColor(1.0f, 1.0f, 1.0f), true
            );
            break;

        default:
            break;
    }

    Widget::draw(renderer);
}

void KeyboardLayout::Row::Key::touchPopEvent()
{
    Keyboard* keyboard = dynamic_cast<Keyboard*>(this->parent()->parent()->parent());

    switch (m_extendedKey)
    {
        case ExtendedKey::BACKSPACE:
            keyboard->input()->popCharFromInput();
            break;

        case ExtendedKey::SPACE:
            keyboard->input()->addCharToInput(" ");
            break;

        case ExtendedKey::SEND:
            keyboard->send();
            break;

        case ExtendedKey::SHIFT_ON:
            keyboard->changeCase(KeyboardLayout::KeyCase::UPPER);
            break;

        case ExtendedKey::SHIFT_OFF:
            keyboard->changeCase(KeyboardLayout::KeyCase::LOWER);
            break;

        case ExtendedKey::LANG:
            keyboard->toggleLang();
            break;

        case ExtendedKey::NONE:
            if (!m_utf8Value.empty()) keyboard->input()->addCharToInput(m_utf8Value);
            else keyboard->input()->addCp1251Char(m_value);
            break;
    }
}

KeyboardLayoutLowerENG::KeyboardLayoutLowerENG()
        : KeyboardLayout()
{

}

void KeyboardLayoutLowerENG::performLayout()
{
    m_rows[0]->setPadding(0.0f);
    m_rows[0]->setSpacing(0.0f);
    m_rows[0]->addKey(std::string ("q"), 'q');
    m_rows[0]->addKey(std::string ("w"), 'w');
    m_rows[0]->addKey(std::string ("e"), 'e');
    m_rows[0]->addKey(std::string ("r"), 'r');
    m_rows[0]->addKey(std::string ("t"), 't');
    m_rows[0]->addKey(std::string ("y"), 'y');
    m_rows[0]->addKey(std::string ("u"), 'u');
    m_rows[0]->addKey(std::string ("i"), 'i');
    m_rows[0]->addKey(std::string ("o"), 'o');
    m_rows[0]->addKey(std::string ("p"), 'p');

    ImVec2 keySize = ImVec2(width() / 10, UISettings::keyboardRowHeight());
    float padding = keySize.x / 2;
    m_rows[1]->setPadding(0.0f);
    m_rows[1]->setSpacing(0.0f);
    m_rows[1]->setPaddingLeft(padding);
    m_rows[1]->setPaddingRight(padding);
    m_rows[1]->addKey(std::string ("a"), 'a');
    m_rows[1]->addKey(std::string ("s"), 's');
    m_rows[1]->addKey(std::string ("d"), 'd');
    m_rows[1]->addKey(std::string ("f"), 'f');
    m_rows[1]->addKey(std::string ("g"), 'g');
    m_rows[1]->addKey(std::string ("h"), 'h');
    m_rows[1]->addKey(std::string ("j"), 'j');
    m_rows[1]->addKey(std::string ("k"), 'k');
    m_rows[1]->addKey(std::string ("l"), 'l');

    m_rows[2]->setPadding(0.0f);
    m_rows[2]->setSpacing(0.0f);
    m_rows[2]->addKey(ExtendedKey::SHIFT_ON)->setFixedSize(ImVec2(keySize.x * 1.5f, 0.0f));
    m_rows[2]->addKey(std::string ("z"), 'z');
    m_rows[2]->addKey(std::string ("x"), 'x');
    m_rows[2]->addKey(std::string ("c"), 'c');
    m_rows[2]->addKey(std::string ("v"), 'v');
    m_rows[2]->addKey(std::string ("b"), 'b');
    m_rows[2]->addKey(std::string ("n"), 'n');
    m_rows[2]->addKey(std::string ("m"), 'm');
    m_rows[2]->addKey(ExtendedKey::BACKSPACE)->setFixedSize(ImVec2(keySize.x * 1.5f, 0.0f));

    m_rows[3]->setPadding(0.0f);
    m_rows[3]->setSpacing(0.0f);
    m_rows[3]->addKey(std::string ("/"), '/');
    m_rows[3]->addKey(std::string ("."), '.');
    m_rows[3]->addKey(ExtendedKey::LANG);
    m_rows[3]->addKey(ExtendedKey::SPACE)->setFixedSize(ImVec2(keySize.x * 3, 0.0f));
    m_rows[3]->addKey(std::string ("?"), '?');
    m_rows[3]->addKey(std::string ("!"), '!');
    m_rows[3]->addKey(ExtendedKey::SEND)->setFixedSize(ImVec2(keySize.x * 1.5f, 0.0f));

    KeyboardLayout::performLayout();
}

KeyboardLayoutUpperENG::KeyboardLayoutUpperENG()
        : KeyboardLayout()
{

}

void KeyboardLayoutUpperENG::performLayout()
{
    m_rows[0]->setPadding(0.0f);
    m_rows[0]->setSpacing(0.0f);
    m_rows[0]->addKey(std::string ("Q"), 'Q');
    m_rows[0]->addKey(std::string ("W"), 'W');
    m_rows[0]->addKey(std::string ("E"), 'E');
    m_rows[0]->addKey(std::string ("R"), 'R');
    m_rows[0]->addKey(std::string ("T"), 'T');
    m_rows[0]->addKey(std::string ("Y"), 'Y');
    m_rows[0]->addKey(std::string ("U"), 'U');
    m_rows[0]->addKey(std::string ("I"), 'I');
    m_rows[0]->addKey(std::string ("O"), 'O');
    m_rows[0]->addKey(std::string ("P"), 'P');

    ImVec2 keySize = ImVec2(width() / 10, UISettings::keyboardRowHeight());
    float padding = keySize.x / 2;
    m_rows[1]->setPadding(0.0f);
    m_rows[1]->setSpacing(0.0f);
    m_rows[1]->setPaddingLeft(padding);
    m_rows[1]->setPaddingRight(padding);
    m_rows[1]->addKey(std::string ("A"), 'A');
    m_rows[1]->addKey(std::string ("S"), 'S');
    m_rows[1]->addKey(std::string ("D"), 'D');
    m_rows[1]->addKey(std::string ("F"), 'F');
    m_rows[1]->addKey(std::string ("G"), 'G');
    m_rows[1]->addKey(std::string ("H"), 'H');
    m_rows[1]->addKey(std::string ("J"), 'J');
    m_rows[1]->addKey(std::string ("K"), 'K');
    m_rows[1]->addKey(std::string ("L"), 'L');

    m_rows[2]->setPadding(0.0f);
    m_rows[2]->setSpacing(0.0f);
    m_rows[2]->addKey(ExtendedKey::SHIFT_OFF)->setFixedSize(ImVec2(keySize.x * 1.5f, 0.0f));
    m_rows[2]->addKey(std::string ("Z"), 'Z');
    m_rows[2]->addKey(std::string ("X"), 'X');
    m_rows[2]->addKey(std::string ("C"), 'C');
    m_rows[2]->addKey(std::string ("V"), 'V');
    m_rows[2]->addKey(std::string ("B"), 'B');
    m_rows[2]->addKey(std::string ("N"), 'N');
    m_rows[2]->addKey(std::string ("M"), 'M');
    m_rows[2]->addKey(ExtendedKey::BACKSPACE)->setFixedSize(ImVec2(keySize.x * 1.5f, 0.0f));

    m_rows[3]->setPadding(0.0f);
    m_rows[3]->setSpacing(0.0f);
    m_rows[3]->addKey(std::string ("/"), '/');
    m_rows[3]->addKey(std::string ("."), '.');
    m_rows[3]->addKey(ExtendedKey::LANG);
    m_rows[3]->addKey(ExtendedKey::SPACE)->setFixedSize(ImVec2(keySize.x * 3, 0.0f));
    m_rows[3]->addKey(std::string ("?"), '?');
    m_rows[3]->addKey(std::string ("!"), '!');
    m_rows[3]->addKey(ExtendedKey::SEND)->setFixedSize(ImVec2(keySize.x * 1.5f, 0.0f));

    KeyboardLayout::performLayout();
}

KeyboardLayoutLowerUA::KeyboardLayoutLowerUA()
        : KeyboardLayout()
{

}

void KeyboardLayoutLowerUA::performLayout()
{
    m_rows[0]->setPadding(0.0f);
    m_rows[0]->setSpacing(0.0f);
    m_rows[0]->addKey("й", '\xE9');
    m_rows[0]->addKey("ц", '\xF6');
    m_rows[0]->addKey("у", '\xF3');
    m_rows[0]->addKey("к", '\xEA');
    m_rows[0]->addKey("е", '\xE5');
    m_rows[0]->addKey("н", '\xED');
    m_rows[0]->addKey("г", '\xE3');
    m_rows[0]->addKey("ш", '\xF8');
    m_rows[0]->addKey("щ", '\xF9');
    m_rows[0]->addKey("з", '\xE7');
    m_rows[0]->addKey("х", '\xF5');
    m_rows[0]->addKey("ї", '\xBF');

    m_rows[1]->setPadding(0.0f);
    m_rows[1]->setSpacing(0.0f);
    m_rows[1]->addKey("ф", '\xF4');
    m_rows[1]->addKey("і", '\xB3');
    m_rows[1]->addKey("в", '\xE2');
    m_rows[1]->addKey("а", '\xE0');
    m_rows[1]->addKey("п", '\xEF');
    m_rows[1]->addKey("р", '\xF0');
    m_rows[1]->addKey("о", '\xEE');
    m_rows[1]->addKey("л", '\xEB');
    m_rows[1]->addKey("д", '\xE4');
    m_rows[1]->addKey("ж", '\xE6');
    m_rows[1]->addKey("є", '\xBA');
    m_rows[1]->addKey("ґ", '\xB4');

    ImVec2 keySize = ImVec2(width() / 10, UISettings::keyboardRowHeight());
    m_rows[2]->setPadding(0.0f);
    m_rows[2]->setSpacing(0.0f);
    m_rows[2]->addKey(KeyboardLayout::ExtendedKey::SHIFT_ON)->setFixedSize(ImVec2(keySize.x * 1.5f, 0.0f));
    m_rows[2]->addKey("я", '\xFF');
    m_rows[2]->addKey("ч", '\xF7');
    m_rows[2]->addKey("с", '\xF1');
    m_rows[2]->addKey("м", '\xEC');
    m_rows[2]->addKey("и", '\xE8');
    m_rows[2]->addKey("т", '\xF2');
    m_rows[2]->addKey("ь", '\xFC');
    m_rows[2]->addKey("б", '\xE1');
    m_rows[2]->addKey("ю", '\xFE');
    m_rows[2]->addKey(KeyboardLayout::ExtendedKey::BACKSPACE)->setFixedSize(ImVec2(keySize.x * 1.5f, 0.0f));

    m_rows[3]->setPadding(0.0f);
    m_rows[3]->setSpacing(0.0f);
    m_rows[3]->addKey("/", '/');
    m_rows[3]->addKey(".", '.');
    m_rows[3]->addKey(KeyboardLayout::ExtendedKey::LANG);
    m_rows[3]->addKey(KeyboardLayout::ExtendedKey::SPACE)->setFixedSize(ImVec2(keySize.x * 3, 0.0f));
    m_rows[3]->addKey("?", '?');
    m_rows[3]->addKey("!", '!');
    m_rows[3]->addKey(KeyboardLayout::ExtendedKey::SEND)->setFixedSize(ImVec2(keySize.x * 1.5f, 0.0f));

    KeyboardLayout::performLayout();
}

KeyboardLayoutUpperUA::KeyboardLayoutUpperUA()
        : KeyboardLayout()
{

}

void KeyboardLayoutUpperUA::performLayout()
{
    m_rows[0]->setPadding(0.0f);
    m_rows[0]->setSpacing(0.0f);
    m_rows[0]->addKey("Й", '\xC9');
    m_rows[0]->addKey("Ц", '\xD6');
    m_rows[0]->addKey("У", '\xD3');
    m_rows[0]->addKey("К", '\xCA');
    m_rows[0]->addKey("Е", '\xC5');
    m_rows[0]->addKey("Н", '\xCD');
    m_rows[0]->addKey("Г", '\xC3');
    m_rows[0]->addKey("Ш", '\xD8');
    m_rows[0]->addKey("Щ", '\xD9');
    m_rows[0]->addKey("З", '\xC7');
    m_rows[0]->addKey("Х", '\xD5');
    m_rows[0]->addKey("Ї", '\xAF');

    m_rows[1]->setPadding(0.0f);
    m_rows[1]->setSpacing(0.0f);
    m_rows[1]->addKey("Ф", '\xD4');
    m_rows[1]->addKey("І", '\xB2');
    m_rows[1]->addKey("В", '\xC2');
    m_rows[1]->addKey("А", '\xC0');
    m_rows[1]->addKey("П", '\xCF');
    m_rows[1]->addKey("Р", '\xD0');
    m_rows[1]->addKey("О", '\xCE');
    m_rows[1]->addKey("Л", '\xCB');
    m_rows[1]->addKey("Д", '\xC4');
    m_rows[1]->addKey("Ж", '\xC6');
    m_rows[1]->addKey("Є", '\xAA');
    m_rows[1]->addKey("Ґ", '\xA5');

    ImVec2 keySize = ImVec2(width() / 10, UISettings::keyboardRowHeight());
    m_rows[2]->setPadding(0.0f);
    m_rows[2]->setSpacing(0.0f);
    m_rows[2]->addKey(KeyboardLayout::ExtendedKey::SHIFT_OFF)->setFixedSize(ImVec2(keySize.x * 1.5f, 0.0f));
    m_rows[2]->addKey("Я", '\xDF');
    m_rows[2]->addKey("Ч", '\xD7');
    m_rows[2]->addKey("С", '\xD1');
    m_rows[2]->addKey("М", '\xCC');
    m_rows[2]->addKey("И", '\xC8');
    m_rows[2]->addKey("Т", '\xD2');
    m_rows[2]->addKey("Ь", '\xDC');
    m_rows[2]->addKey("Б", '\xC1');
    m_rows[2]->addKey("Ю", '\xDE');
    m_rows[2]->addKey(KeyboardLayout::ExtendedKey::BACKSPACE)->setFixedSize(ImVec2(keySize.x * 1.5f, 0.0f));

    m_rows[3]->setPadding(0.0f);
    m_rows[3]->setSpacing(0.0f);
    m_rows[3]->addKey("/", '/');
    m_rows[3]->addKey(".", '.');
    m_rows[3]->addKey(KeyboardLayout::ExtendedKey::LANG);
    m_rows[3]->addKey(KeyboardLayout::ExtendedKey::SPACE)->setFixedSize(ImVec2(keySize.x * 3, 0.0f));
    m_rows[3]->addKey("?", '?');
    m_rows[3]->addKey("!", '!');
    m_rows[3]->addKey(KeyboardLayout::ExtendedKey::SEND)->setFixedSize(ImVec2(keySize.x * 1.5f, 0.0f));

    KeyboardLayout::performLayout();
}

KeyboardLayoutLowerRU::KeyboardLayoutLowerRU()
        : KeyboardLayout()
{

}

void KeyboardLayoutLowerRU::performLayout()
{
    m_rows[0]->setPadding(0.0f);
    m_rows[0]->setSpacing(0.0f);
    m_rows[0]->addKey("й", '\xE9');
    m_rows[0]->addKey("ц", '\xF6');
    m_rows[0]->addKey("у", '\xF3');
    m_rows[0]->addKey("к", '\xEA');
    m_rows[0]->addKey("е", '\xE5');
    m_rows[0]->addKey("н", '\xED');
    m_rows[0]->addKey("г", '\xE3');
    m_rows[0]->addKey("ш", '\xF8');
    m_rows[0]->addKey("щ", '\xF9');
    m_rows[0]->addKey("з", '\xE7');
    m_rows[0]->addKey("х", '\xF5');
    m_rows[0]->addKey("ъ", '\xFA');

    m_rows[1]->setPadding(0.0f);
    m_rows[1]->setSpacing(0.0f);
    m_rows[1]->addKey("ф", '\xF4');
    m_rows[1]->addKey("ы", '\xFB');
    m_rows[1]->addKey("в", '\xE2');
    m_rows[1]->addKey("а", '\xE0');
    m_rows[1]->addKey("п", '\xEF');
    m_rows[1]->addKey("р", '\xF0');
    m_rows[1]->addKey("о", '\xEE');
    m_rows[1]->addKey("л", '\xEB');
    m_rows[1]->addKey("д", '\xE4');
    m_rows[1]->addKey("ж", '\xE6');
    m_rows[1]->addKey("э", '\xFD');
    m_rows[1]->addKey("ё", '\xB8');

    ImVec2 keySize = ImVec2(width() / 10, UISettings::keyboardRowHeight());
    m_rows[2]->setPadding(0.0f);
    m_rows[2]->setSpacing(0.0f);
    m_rows[2]->addKey(KeyboardLayout::ExtendedKey::SHIFT_ON)->setFixedSize(ImVec2(keySize.x * 1.5f, 0.0f));
    m_rows[2]->addKey("я", '\xFF');
    m_rows[2]->addKey("ч", '\xF7');
    m_rows[2]->addKey("с", '\xF1');
    m_rows[2]->addKey("м", '\xEC');
    m_rows[2]->addKey("и", '\xE8');
    m_rows[2]->addKey("т", '\xF2');
    m_rows[2]->addKey("ь", '\xFC');
    m_rows[2]->addKey("б", '\xE1');
    m_rows[2]->addKey("ю", '\xFE');
    m_rows[2]->addKey(KeyboardLayout::ExtendedKey::BACKSPACE)->setFixedSize(ImVec2(keySize.x * 1.5f, 0.0f));

    m_rows[3]->setPadding(0.0f);
    m_rows[3]->setSpacing(0.0f);
    m_rows[3]->addKey("/", '/');
    m_rows[3]->addKey(".", '.');
    m_rows[3]->addKey(KeyboardLayout::ExtendedKey::LANG);
    m_rows[3]->addKey(KeyboardLayout::ExtendedKey::SPACE)->setFixedSize(ImVec2(keySize.x * 3, 0.0f));
    m_rows[3]->addKey("?", '?');
    m_rows[3]->addKey("!", '!');
    m_rows[3]->addKey(KeyboardLayout::ExtendedKey::SEND)->setFixedSize(ImVec2(keySize.x * 1.5f, 0.0f));

    KeyboardLayout::performLayout();
}

KeyboardLayoutUpperRU::KeyboardLayoutUpperRU()
        : KeyboardLayout()
{

}

void KeyboardLayoutUpperRU::performLayout()
{
    m_rows[0]->setPadding(0.0f);
    m_rows[0]->setSpacing(0.0f);
    m_rows[0]->addKey("Й", '\xC9');
    m_rows[0]->addKey("Ц", '\xD6');
    m_rows[0]->addKey("У", '\xD3');
    m_rows[0]->addKey("К", '\xCA');
    m_rows[0]->addKey("Е", '\xC5');
    m_rows[0]->addKey("Н", '\xCD');
    m_rows[0]->addKey("Г", '\xC3');
    m_rows[0]->addKey("Ш", '\xD8');
    m_rows[0]->addKey("Щ", '\xD9');
    m_rows[0]->addKey("З", '\xC7');
    m_rows[0]->addKey("Х", '\xD5');
    m_rows[0]->addKey("Ъ", '\xDA');

    m_rows[1]->setPadding(0.0f);
    m_rows[1]->setSpacing(0.0f);
    m_rows[1]->addKey("Ф", '\xD4');
    m_rows[1]->addKey("Ы", '\xDB');
    m_rows[1]->addKey("В", '\xC2');
    m_rows[1]->addKey("А", '\xC0');
    m_rows[1]->addKey("П", '\xCF');
    m_rows[1]->addKey("Р", '\xD0');
    m_rows[1]->addKey("О", '\xCE');
    m_rows[1]->addKey("Л", '\xCB');
    m_rows[1]->addKey("Д", '\xC4');
    m_rows[1]->addKey("Ж", '\xC6');
    m_rows[1]->addKey("Э", '\xDD');
    m_rows[1]->addKey("Ё", '\xA8');

    ImVec2 keySize = ImVec2(width() / 10, UISettings::keyboardRowHeight());
    m_rows[2]->setPadding(0.0f);
    m_rows[2]->setSpacing(0.0f);
    m_rows[2]->addKey(KeyboardLayout::ExtendedKey::SHIFT_OFF)->setFixedSize(ImVec2(keySize.x * 1.5f, 0.0f));
    m_rows[2]->addKey("Я", '\xDF');
    m_rows[2]->addKey("Ч", '\xD7');
    m_rows[2]->addKey("С", '\xD1');
    m_rows[2]->addKey("М", '\xCC');
    m_rows[2]->addKey("И", '\xC8');
    m_rows[2]->addKey("Т", '\xD2');
    m_rows[2]->addKey("Ь", '\xDC');
    m_rows[2]->addKey("Б", '\xC1');
    m_rows[2]->addKey("Ю", '\xDE');
    m_rows[2]->addKey(KeyboardLayout::ExtendedKey::BACKSPACE)->setFixedSize(ImVec2(keySize.x * 1.5f, 0.0f));

    m_rows[3]->setPadding(0.0f);
    m_rows[3]->setSpacing(0.0f);
    m_rows[3]->addKey("/", '/');
    m_rows[3]->addKey(".", '.');
    m_rows[3]->addKey(KeyboardLayout::ExtendedKey::LANG);
    m_rows[3]->addKey(KeyboardLayout::ExtendedKey::SPACE)->setFixedSize(ImVec2(keySize.x * 3, 0.0f));
    m_rows[3]->addKey("?", '?');
    m_rows[3]->addKey("!", '!');
    m_rows[3]->addKey(KeyboardLayout::ExtendedKey::SEND)->setFixedSize(ImVec2(keySize.x * 1.5f, 0.0f));

    KeyboardLayout::performLayout();
}

KeyboardLayoutNUM::KeyboardLayoutNUM()
        : KeyboardLayout()
{

}

void KeyboardLayoutNUM::performLayout()
{
    m_rows[0]->setPadding(0.0f);
    m_rows[0]->setSpacing(0.0f);
    m_rows[0]->addKey(std::string ("1"), '1');
    m_rows[0]->addKey(std::string ("2"), '2');
    m_rows[0]->addKey(std::string ("3"), '3');
    m_rows[0]->addKey(std::string ("4"), '4');
    m_rows[0]->addKey(std::string ("5"), '5');
    m_rows[0]->addKey(std::string ("6"), '6');
    m_rows[0]->addKey(std::string ("7"), '7');
    m_rows[0]->addKey(std::string ("8"), '8');
    m_rows[0]->addKey(std::string ("9"), '9');
    m_rows[0]->addKey(std::string ("0"), '0');

    m_rows[1]->setPadding(0.0f);
    m_rows[1]->setSpacing(0.0f);
    m_rows[1]->addKey(std::string ("@"), '@');
    m_rows[1]->addKey(std::string ("#"), '#');
    m_rows[1]->addKey(std::string ("$"), '$');
    m_rows[1]->addKey(std::string ("%"), '%');
    m_rows[1]->addKey(std::string ("\""), '\"');
    m_rows[1]->addKey(std::string ("*"), '*');
    m_rows[1]->addKey(std::string ("("), '(');
    m_rows[1]->addKey(std::string (")"), ')');
    m_rows[1]->addKey(std::string ("-"), '-');
    m_rows[1]->addKey(std::string ("_"), '_');

    m_rows[2]->setPadding(0.0f);
    m_rows[2]->setSpacing(0.0f);
    m_rows[2]->addKey(std::string ("."), '.');
    m_rows[2]->addKey(std::string (":"), ':');
    m_rows[2]->addKey(std::string (";"), ';');
    m_rows[2]->addKey(std::string ("+"), '+');
    m_rows[2]->addKey(std::string ("="), '=');
    m_rows[2]->addKey(std::string ("<"), '<');
    m_rows[2]->addKey(std::string (">"), '>');
    m_rows[2]->addKey(std::string ("["), '[');
    m_rows[2]->addKey(std::string ("]"), ']');
    m_rows[2]->addKey(ExtendedKey::BACKSPACE);

    ImVec2 keySize = ImVec2(width() / 10, UISettings::keyboardRowHeight());

    m_rows[3]->setPadding(0.0f);
    m_rows[3]->setSpacing(0.0f);
    m_rows[3]->addKey(std::string ("/"), '/');
    m_rows[3]->addKey(std::string (","), ',');
    m_rows[3]->addKey(ExtendedKey::LANG);
    m_rows[3]->addKey(ExtendedKey::SPACE)->setFixedSize(ImVec2(keySize.x * 3, 0.0f));
    m_rows[3]->addKey(std::string ("?"), '?');
    m_rows[3]->addKey(std::string ("!"), '!');
    m_rows[3]->addKey(ExtendedKey::SEND)->setFixedSize(ImVec2(keySize.x * 1.5f, 0.0f));

    KeyboardLayout::performLayout();
}

// ============================================================================
// b581: АРАБСКАЯ И ПЕРСИДСКАЯ РАСКЛАДКИ.
// Клавиши шлют готовые строки UTF-8 (2 байта на букву): вход клавиатуры теперь
// хранится в UTF-8, а на сервер уходит CP1251, если строка в неё переводится,
// иначе — UTF-8 как есть (см. Encoding::Utf8ToCp1251OrRaw).
// Регистра в арабском/персидском нет, shift-клавиши нет.
// ============================================================================

KeyboardLayoutAR::KeyboardLayoutAR()
        : KeyboardLayout()
{
}

void KeyboardLayoutAR::performLayout()
{
    ImVec2 keySize = ImVec2(width() / 11, UISettings::keyboardRowHeight());

    m_rows[0]->setPadding(0.0f);
    m_rows[0]->setSpacing(0.0f);
    m_rows[0]->addKey("ض", std::string("ض"));
    m_rows[0]->addKey("ص", std::string("ص"));
    m_rows[0]->addKey("ث", std::string("ث"));
    m_rows[0]->addKey("ق", std::string("ق"));
    m_rows[0]->addKey("ف", std::string("ف"));
    m_rows[0]->addKey("غ", std::string("غ"));
    m_rows[0]->addKey("ع", std::string("ع"));
    m_rows[0]->addKey("ه", std::string("ه"));
    m_rows[0]->addKey("خ", std::string("خ"));
    m_rows[0]->addKey("ح", std::string("ح"));
    m_rows[0]->addKey("ج", std::string("ج"));

    m_rows[1]->setPadding(0.0f);
    m_rows[1]->setSpacing(0.0f);
    m_rows[1]->setPaddingLeft(keySize.x / 2);
    m_rows[1]->setPaddingRight(keySize.x / 2);
    m_rows[1]->addKey("ش", std::string("ش"));
    m_rows[1]->addKey("س", std::string("س"));
    m_rows[1]->addKey("ي", std::string("ي"));
    m_rows[1]->addKey("ب", std::string("ب"));
    m_rows[1]->addKey("ل", std::string("ل"));
    m_rows[1]->addKey("ا", std::string("ا"));
    m_rows[1]->addKey("ت", std::string("ت"));
    m_rows[1]->addKey("ن", std::string("ن"));
    m_rows[1]->addKey("م", std::string("م"));
    m_rows[1]->addKey("ك", std::string("ك"));

    m_rows[2]->setPadding(0.0f);
    m_rows[2]->setSpacing(0.0f);
    m_rows[2]->addKey("ظ", std::string("ظ"));
    m_rows[2]->addKey("ط", std::string("ط"));
    m_rows[2]->addKey("ذ", std::string("ذ"));
    m_rows[2]->addKey("د", std::string("د"));
    m_rows[2]->addKey("ز", std::string("ز"));
    m_rows[2]->addKey("ر", std::string("ر"));
    m_rows[2]->addKey("و", std::string("و"));
    m_rows[2]->addKey("ة", std::string("ة"));
    m_rows[2]->addKey("ى", std::string("ى"));
    m_rows[2]->addKey(ExtendedKey::BACKSPACE)->setFixedSize(ImVec2(keySize.x * 2.0f, 0.0f));

    m_rows[3]->setPadding(0.0f);
    m_rows[3]->setSpacing(0.0f);
    m_rows[3]->addKey("،", std::string("،"));
    m_rows[3]->addKey(".", '.');
    m_rows[3]->addKey(ExtendedKey::LANG);
    m_rows[3]->addKey(ExtendedKey::SPACE)->setFixedSize(ImVec2(keySize.x * 3, 0.0f));
    m_rows[3]->addKey("؟", std::string("؟"));
    m_rows[3]->addKey("!", '!');
    m_rows[3]->addKey(ExtendedKey::SEND)->setFixedSize(ImVec2(keySize.x * 1.5f, 0.0f));

    KeyboardLayout::performLayout();
}

KeyboardLayoutFA::KeyboardLayoutFA()
        : KeyboardLayout()
{
}

void KeyboardLayoutFA::performLayout()
{
    ImVec2 keySize = ImVec2(width() / 12, UISettings::keyboardRowHeight());

    m_rows[0]->setPadding(0.0f);
    m_rows[0]->setSpacing(0.0f);
    m_rows[0]->addKey("ض", std::string("ض"));
    m_rows[0]->addKey("ص", std::string("ص"));
    m_rows[0]->addKey("ث", std::string("ث"));
    m_rows[0]->addKey("ق", std::string("ق"));
    m_rows[0]->addKey("ف", std::string("ف"));
    m_rows[0]->addKey("غ", std::string("غ"));
    m_rows[0]->addKey("ع", std::string("ع"));
    m_rows[0]->addKey("ه", std::string("ه"));
    m_rows[0]->addKey("خ", std::string("خ"));
    m_rows[0]->addKey("ح", std::string("ح"));
    m_rows[0]->addKey("ج", std::string("ج"));
    m_rows[0]->addKey("چ", std::string("چ"));

    m_rows[1]->setPadding(0.0f);
    m_rows[1]->setSpacing(0.0f);
    m_rows[1]->setPaddingLeft(keySize.x / 2);
    m_rows[1]->setPaddingRight(keySize.x / 2);
    m_rows[1]->addKey("ش", std::string("ش"));
    m_rows[1]->addKey("س", std::string("س"));
    m_rows[1]->addKey("ی", std::string("ی"));
    m_rows[1]->addKey("ب", std::string("ب"));
    m_rows[1]->addKey("ل", std::string("ل"));
    m_rows[1]->addKey("ا", std::string("ا"));
    m_rows[1]->addKey("ت", std::string("ت"));
    m_rows[1]->addKey("ن", std::string("ن"));
    m_rows[1]->addKey("م", std::string("م"));
    m_rows[1]->addKey("ک", std::string("ک"));
    m_rows[1]->addKey("گ", std::string("گ"));

    m_rows[2]->setPadding(0.0f);
    m_rows[2]->setSpacing(0.0f);
    m_rows[2]->addKey("ظ", std::string("ظ"));
    m_rows[2]->addKey("ط", std::string("ط"));
    m_rows[2]->addKey("ذ", std::string("ذ"));
    m_rows[2]->addKey("د", std::string("د"));
    m_rows[2]->addKey("ز", std::string("ز"));
    m_rows[2]->addKey("ر", std::string("ر"));
    m_rows[2]->addKey("و", std::string("و"));
    m_rows[2]->addKey("پ", std::string("پ"));
    m_rows[2]->addKey("ژ", std::string("ژ"));
    m_rows[2]->addKey(ExtendedKey::BACKSPACE)->setFixedSize(ImVec2(keySize.x * 2.0f, 0.0f));

    m_rows[3]->setPadding(0.0f);
    m_rows[3]->setSpacing(0.0f);
    m_rows[3]->addKey("،", std::string("،"));
    m_rows[3]->addKey(".", '.');
    m_rows[3]->addKey(ExtendedKey::LANG);
    m_rows[3]->addKey(ExtendedKey::SPACE)->setFixedSize(ImVec2(keySize.x * 3, 0.0f));
    m_rows[3]->addKey("؟", std::string("؟"));
    m_rows[3]->addKey("!", '!');
    m_rows[3]->addKey(ExtendedKey::SEND)->setFixedSize(ImVec2(keySize.x * 1.5f, 0.0f));

    KeyboardLayout::performLayout();
}

KeyboardHistory::KeyboardHistory()
{
    m_index = 0;
    m_count = 0;
    m_vMessages.resize(KEYBOARD_MAX_HISTORY_MESSAGES);
}

void KeyboardHistory::add(const std::string& input)
{
    for (int i = KEYBOARD_MAX_HISTORY_MESSAGES - 2; i > 0; i--)
    {
        std::string str = m_vMessages[i];
        m_vMessages[i] = m_vMessages[i - 1];
        m_vMessages[i - 1] = str;
    }

    m_vMessages[0] = input;
    if (m_count < KEYBOARD_MAX_HISTORY_MESSAGES) m_count++;
}

void KeyboardHistory::reset()
{
    m_index = 0;
}

const std::string KeyboardHistory::next()
{
    if (m_count == 0) return "";

    std::string str = m_vMessages[m_index];

    if (m_index < m_count - 1) m_index++;
    return str;
}

const std::string KeyboardHistory::prev()
{
    if (m_count == 0) return "";

    std::string str = m_vMessages[m_index];
    if (m_index > 0) m_index--;
    return str;
}