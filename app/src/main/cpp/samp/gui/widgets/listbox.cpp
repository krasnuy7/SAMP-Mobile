#include "gui/gui.h"

/* ListBox */

ListBox::ListBox()
{
	m_panel = new Panel();
	this->addChild(m_panel);
}

void ListBox::setItemSize(const ImVec2& size)
{
	m_panel->setItemSize(size);
}

void ListBox::addItem(ListBoxItem* item)
{
	m_panel->addItem(item);
}

void ListBox::removeItem(int index)
{
	m_panel->removeItem(index);
}

// b543 (18.11.2026): полная пересборка — снести все строки разом.
void ListBox::clear()
{
	while (m_panel->childCount() > 0)
		m_panel->removeChild(0);   // Widget::removeChild(int) удаляет объект

	m_panel->resetItems();
	m_panel->performLayout();
}

/* ListBox::Panel */

ListBox::Panel::Panel()
{
	m_itemSize = ImVec2(0.0f, 0.0f);
	m_activeItemIndex = -1;
	m_itemsCount = 0;
}

void ListBox::Panel::performLayout()
{
	/* ��������� ��� �������� */
	for (auto c : children())
	{
		// b546: в чате высота строки своя (перенос по словам) — задаём только ширину.
		if (m_bVariableHeight)
		{
			c->setWidth(m_itemSize.x);
			c->performLayout();
		}
		else
		{
			c->setFixedSize(m_itemSize);
			c->performLayout();
		}
	}

	/* ��������� �������� */
	ImVec2 item_pos = ImVec2(0.0f, 0.0f);

	for (auto c : children())
	{
		c->setPosition(item_pos);
		item_pos += ImVec2(0.0f, c->height());
	}

	this->setSize(ImVec2(m_itemSize.x, item_pos.y));
}

void ListBox::Panel::draw(ImGuiRenderer* renderer)
{
	float boxPosY1 = parent()->absolutePosition().y - m_itemSize.y;
	float boxPosY2 = parent()->absolutePosition().y + parent()->height();

	for (auto item : children())
	{
		float posY = item->absolutePosition().y;
		if (posY >= boxPosY1 && posY <= boxPosY2)
		{
			item->draw(renderer);
		}
	}
}

void ListBox::Panel::setItemSize(const ImVec2& size)
{
	m_itemSize = size;
}

void ListBox::Panel::addItem(ListBoxItem* item)
{
	if(item->selectable()) 
		item->setIndex(m_itemsCount++);

	this->addChild(item);
	this->performLayout();
}

void ListBox::Panel::removeItem(int index)
{
	this->removeChild(index);
	this->performLayout();
}

// b543: после clear() нумерация и выделение начинаются заново.
void ListBox::Panel::resetItems()
{
	m_itemsCount = 0;
	m_activeItemIndex = -1;
}

/* ListBoxItem */

ListBoxItem::ListBoxItem(bool selectable)
{
	m_index = -1;
	m_selectable = selectable;
}

void ListBoxItem::activateEvent(bool active)
{
	if (!m_selectable) return;

	if (active) {
		dynamic_cast<ListBox::Panel*>(parent())->setActiveItemIndex(m_index);
	}
}

bool ListBoxItem::selected()
{
	if (!m_selectable) return false;
	return dynamic_cast<ListBox::Panel*>(parent())->activeItemIndex() == m_index;
}