#include "../../../main.h"
#include "gui/gui.h"

#include <sstream>
#include <algorithm>

/* ListWidget */

TabListWidget::TabListWidget()
	: ListBox()
{
	m_itemSize = { 0.0f, UISettings::dialogListItemHeight() };
}

void TabListWidget::performLayout()
{
	m_itemSize.x = ImMax(m_itemSize.x, this->minSize().x);
	this->setItemSize(m_itemSize);
	ListBox::performLayout();
}

void TabListWidget::assemble(const std::string& data)
{
	std::vector < std::vector<Label*> > vRows;

	/* ������ ������ */
	std::stringstream ss_data(data);
	std::string s_row;
	while (std::getline(ss_data, s_row, '\n'))
	{
		if (s_row.length() == 0) continue;

		std::vector<Label*> vRowItems;

		/* ������ �������� ����� */
		std::stringstream ss_row(s_row);
		std::string s_item;
		while (std::getline(ss_row, s_item, '\t'))
		{
			Label* label = new Label(s_item, ImColor(1.0f, 1.0f, 1.0f), false, UISettings::fontSize() / 2);
			label->performLayout();
			vRowItems.push_back(label);
		}

		vRows.push_back(vRowItems);
	}

	/* ������������ ����������� ������ ��� ������� ������� */
	std::vector<float> vColumnsWidth;
	for (int r_idx = 0; r_idx < vRows.size(); r_idx++)
	{
		for (int c_idx = 0; c_idx < vRows[r_idx].size(); c_idx++)
		{
			if (vColumnsWidth.size() < (c_idx + 1)) {
				vColumnsWidth.push_back(0.0f);
			}

			vColumnsWidth[c_idx] = std::max(vColumnsWidth[c_idx], vRows[r_idx][c_idx]->width());
		}
	}

	float max_width = 0.0f;
	for (int r_idx = 0; r_idx < vRows.size(); r_idx++)
	{
		ItemWidget* item = new ItemWidget(r_idx == 0 ? false : true);
		this->addItem(item);

		float pos_x = UISettings::padding();
		for (int c_idx = 0; c_idx < vRows[r_idx].size(); c_idx++)
		{
			Label* l = vRows[r_idx][c_idx];
			item->add(l, pos_x);
			pos_x += vColumnsWidth[c_idx] + UISettings::padding() * 5;
			max_width = std::max(max_width, pos_x);
		}
	}

	m_itemSize.x = max_width;
}

// b543 (18.11.2026): список длиннее окна, а прокрутка была невидима — игрок не
// знал, что можно листать. Полоса справа считается по фактическому положению
// панели (ScrollPanel двигает единственного ребёнка).
void TabListWidget::draw(ImGuiRenderer* renderer)
{
	ListBox::draw(renderer);

	if (children().empty()) return;
	Widget* pPanel = children()[0];
	const float fContentH = pPanel->height();
	const float fViewH = height();
	if (fContentH <= fViewH + 1.0f) return;

	const float fBarW = ImMax(3.0f, UISettings::fontSize() * 0.15f);
	const float fThumbH = ImMax(fBarW * 3.0f, fViewH * (fViewH / fContentH));
	const float fMaxScroll = fContentH - fViewH;
	const float fOffset = -pPanel->position().y;
	const float fT = (fMaxScroll > 0.0f) ? ImClamp(fOffset / fMaxScroll, 0.0f, 1.0f) : 0.0f;

	const ImVec2 a = absolutePosition();
	const ImVec2 t1(a.x + width() - fBarW - 2.0f, a.y + fT * (fViewH - fThumbH));
	const ImVec2 t2(t1.x + fBarW, t1.y + fThumbH);
	renderer->drawRect(t1, t2, ImColor(1.0f, 1.0f, 1.0f, 0.35f), true, fBarW * 0.5f);
}

/* ListWidget::ItemWidget */
TabListWidget::ItemWidget::ItemWidget(bool selectable)
	: ListBoxItem(selectable)
{

}

void TabListWidget::ItemWidget::performLayout()
{
	for (auto item : m_itemsData)
	{
		Label* l = item.label;
		l->setPosition(ImVec2(
			item.pos_x,
			(height() - l->height()) / 2)
		);
	}
}

void TabListWidget::ItemWidget::draw(ImGuiRenderer* renderer)
{
	if (this->selected()) renderer->drawRect(absolutePosition(), absolutePosition() + size(), ImColor(0x64, 0x95, 0xED)/*ImColor(0.7f, 0.1f, 0.1f)*/, true);
	ListBoxItem::draw(renderer);
}

void TabListWidget::ItemWidget::add(Label* label, float pos_x)
{
	ItemData data;
	data.label = label;
	data.pos_x = pos_x;
	m_itemsData.push_back(data);

	this->addChild(label);
}