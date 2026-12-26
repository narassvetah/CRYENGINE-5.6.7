// Copyright 2001-2019 Crytek GmbH / Crytek Group. All rights reserved.

#include "stdafx.h"
#include "ConstantsWidget.h"
#include "EnvironmentEditor.h"

#include <Serialization/QPropertyTreeLegacy/QPropertyTreeLegacy.h>
#include <IUndoObject.h>

#include <CrySerialization/IArchiveHost.h>
#include <CrySystem/ISystem.h>

#include <QCloseEvent>
#include <QVBoxLayout>

// LUMETRI_CURVES
#include <Cry3DEngine/LumetriCurves.h>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <functional>

// LUMETRI_CURVES begin
namespace
{
class CLumetriCurveView : public QWidget
{
public:
	std::function<SLumetriCurves*()> data;
	std::function<void()>            beginEdit, preview, endEdit;
	int                              key = 0;
	int                              channel = 0;

	CLumetriCurveView()
	{
		setMinimumHeight(260);
		setToolTip("Left click: add or drag a point. Right click: delete a point.");
	}

private:
	SLumetriCurveKey* Key() const
	{
		SLumetriCurves* const pCurves = data ? data() : nullptr;
		return pCurves && key >= 0 && key < int(pCurves->keys.size()) ? &pCurves->keys[key] : nullptr;
	}

	QPointF ToScreen(float x, float y) const { return QPointF(4.0 + x * (width() - 8), 4.0 + (1.0f - y) * (height() - 8)); }
	float   ToX(const QPoint& p) const       { return std::min(std::max((p.x() - 4.0f) / std::max(width() - 8, 1), 0.0f), 1.0f); }
	float   ToY(const QPoint& p) const       { return std::min(std::max(1.0f - (p.y() - 4.0f) / std::max(height() - 8, 1), 0.0f), 1.0f); }

	virtual void paintEvent(QPaintEvent*) override
	{
		QPainter painter(this);
		painter.fillRect(rect(), QColor(35, 35, 35));
		if (channel >= eLumetriCurve_HueVsHue && channel <= eLumetriCurve_HueVsLuma)
			for (int x = 0; x < width(); ++x)
				painter.fillRect(x, height() - 10, 1, 10, QColor::fromHsv(x * 359 / std::max(width(), 1), 200, 200));

		painter.setPen(QColor(70, 70, 70));
		for (int i = 0; i <= 4; ++i)
		{
			painter.drawLine(ToScreen(i * 0.25f, 0), ToScreen(i * 0.25f, 1));
			painter.drawLine(ToScreen(0, i * 0.25f), ToScreen(1, i * 0.25f));
		}

		const SLumetriCurveKey* const pKey = Key();
		if (!pKey)
		{
			painter.setPen(Qt::white);
			painter.drawText(rect(), Qt::AlignCenter, "Press \"Add key\" to start");
			return;
		}

		static const QColor colors[eLumetriCurve_Count] = { Qt::white, Qt::red, Qt::green, QColor(80, 140, 255), Qt::yellow, Qt::yellow, Qt::yellow, Qt::yellow };
		painter.setRenderHint(QPainter::Antialiasing);
		painter.setPen(QPen(colors[channel], 2));
		QPointF last = ToScreen(0, pKey->Evaluate(channel, 0));
		for (int i = 1; i <= 128; ++i)
		{
			const QPointF next = ToScreen(i / 128.0f, pKey->Evaluate(channel, i / 128.0f));
			painter.drawLine(last, next);
			last = next;
		}
		painter.setBrush(colors[channel]);
		for (const SLumetriPoint& point : pKey->points[channel])
			painter.drawEllipse(ToScreen(point.x, point.y), 4, 4);
	}

	int Find(const SLumetriCurveKey& k, const QPoint& pos) const
	{
		for (const SLumetriPoint& point : k.points[channel])
			if ((ToScreen(point.x, point.y) - pos).manhattanLength() < 12)
				return point.id;
		return 0;
	}

	virtual void mousePressEvent(QMouseEvent* pEvent) override
	{
		SLumetriCurveKey* const pKey = Key();
		if (!pKey || m_dragId || (pEvent->button() != Qt::LeftButton && pEvent->button() != Qt::RightButton))
			return;

		int id = Find(*pKey, pEvent->pos());
		std::vector<SLumetriPoint>& points = pKey->points[channel];

		if (pEvent->button() == Qt::RightButton)
		{
			if (!id) return;
			beginEdit();
			points.erase(std::remove_if(points.begin(), points.end(), [id](const SLumetriPoint& p) { return p.id == id; }), points.end());
			endEdit();
			update();
			return;
		}

		beginEdit();
		if (!id)
		{
			SLumetriPoint point;
			point.id = id = data()->nextId++;
			point.x = ToX(pEvent->pos());
			point.y = ToY(pEvent->pos());
			auto it = points.begin();
			while (it != points.end() && it->x < point.x) ++it;
			points.insert(it, point);
		}
		m_dragId = id;
		preview();
		update();
	}

	virtual void mouseMoveEvent(QMouseEvent* pEvent) override
	{
		SLumetriCurveKey* const pKey = Key();
		if (!pKey || !m_dragId)
			return;

		std::vector<SLumetriPoint>& points = pKey->points[channel];
		for (size_t i = 0; i < points.size(); ++i)
		{
			if (points[i].id != m_dragId) continue;
			// a point cannot pass its neighbours
			const float lo = i > 0 ? points[i - 1].x + 0.005f : 0.0f;
			const float hi = i + 1 < points.size() ? points[i + 1].x - 0.005f : 1.0f;
			points[i].x = std::min(std::max(ToX(pEvent->pos()), lo), std::max(lo, hi));
			points[i].y = ToY(pEvent->pos());
		}
		preview();
		update();
	}

	virtual void mouseReleaseEvent(QMouseEvent* pEvent) override
	{
		if (m_dragId && pEvent->button() == Qt::LeftButton)
		{
			m_dragId = 0;
			endEdit();
		}
	}

	int m_dragId = 0;
};
}

class CLumetriCurvePanel : public QWidget
{
public:
	CLumetriCurveView*     view;
	std::function<float()> currentHour;

	CLumetriCurvePanel()
	{
		view = new CLumetriCurveView;
		m_pChannel = new QComboBox;
		m_pChannel->addItems(QStringList() << "RGB Master" << "Red" << "Green" << "Blue" << "Hue vs Hue" << "Hue vs Saturation" << "Hue vs Luma" << "Luma vs Saturation");
		m_pKeys = new QComboBox;
		QPushButton* const pAdd = new QPushButton("Add key");
		QPushButton* const pRemove = new QPushButton("Delete key");
		QPushButton* const pReset = new QPushButton("Reset curve");

		QHBoxLayout* const pTop = new QHBoxLayout;
		pTop->addWidget(m_pKeys, 1);
		pTop->addWidget(pAdd);
		pTop->addWidget(pRemove);
		QHBoxLayout* const pSecond = new QHBoxLayout;
		pSecond->addWidget(m_pChannel, 1);
		pSecond->addWidget(pReset);
		QVBoxLayout* const pLayout = new QVBoxLayout(this);
		pLayout->setContentsMargins(0, 0, 0, 0);
		pLayout->addWidget(new QLabel("Lumetri Curves (time keys)"));
		pLayout->addLayout(pTop);
		pLayout->addLayout(pSecond);
		pLayout->addWidget(view);

		const auto activated = static_cast<void (QComboBox::*)(int)>(&QComboBox::activated);
		connect(m_pChannel, activated, this, [this](int i) { view->channel = i; view->update(); });
		connect(m_pKeys, activated, this, [this](int i) { view->key = i; view->update(); });
		connect(pAdd, &QPushButton::clicked, this, [this]() { AddKey(); });
		connect(pRemove, &QPushButton::clicked, this, [this]() { Edit([](SLumetriCurves& c, int key, int) { c.keys.erase(c.keys.begin() + key); }); });
		connect(pReset, &QPushButton::clicked, this, [this]() { Edit([](SLumetriCurves& c, int key, int channel) { c.keys[key].points[channel].clear(); }); });
	}

	void Refresh()
	{
		m_pKeys->clear();
		if (SLumetriCurves* const pCurves = view->data ? view->data() : nullptr)
		{
			for (const SLumetriCurveKey& key : pCurves->keys)
			{
				const int minutes = int(key.hour * 60.0f + 0.5f);
				m_pKeys->addItem(QString("Key %1:%2").arg(minutes / 60, 2, 10, QChar('0')).arg(minutes % 60, 2, 10, QChar('0')));
			}
			view->key = std::max(0, std::min(view->key, int(pCurves->keys.size()) - 1));
			m_pKeys->setCurrentIndex(view->key);
		}
		view->update();
	}

private:
	template<class F> void Edit(F change)
	{
		SLumetriCurves* const pCurves = view->data ? view->data() : nullptr;
		if (!pCurves || view->key < 0 || view->key >= int(pCurves->keys.size()))
			return;
		view->beginEdit();
		change(*pCurves, view->key, view->channel);
		view->endEdit();
		Refresh();
	}

	// New key at the current time of day, starting as a copy of the selected one.
	void AddKey()
	{
		SLumetriCurves* const pCurves = view->data ? view->data() : nullptr;
		if (!pCurves)
			return;

		SLumetriCurveKey key;
		if (view->key >= 0 && view->key < int(pCurves->keys.size()))
			key = pCurves->keys[view->key];
		key.hour = currentHour();

		size_t at = 0;
		while (at < pCurves->keys.size() && pCurves->keys[at].hour < key.hour - 0.01f) ++at;

		view->beginEdit();
		if (at < pCurves->keys.size() && std::fabs(pCurves->keys[at].hour - key.hour) <= 0.01f)
			view->key = int(at); // a key already exists here
		else
		{
			pCurves->keys.insert(pCurves->keys.begin() + at, key);
			view->key = int(at);
		}
		view->endEdit();
		Refresh();
	}

	QComboBox* m_pChannel;
	QComboBox* m_pKeys;
};
// LUMETRI_CURVES end


class CConstantsWidget::CUndoConstPropTreeCommand : public IUndoObject
{
public:
	CUndoConstPropTreeCommand(const CEnvironmentEditor& envEditor, CConstantsWidget* pParentWnd)
		: m_envEditor(envEditor)
		, m_pParentWnd(pParentWnd)
	{
		ITimeOfDay::IPreset* const pPreset = m_envEditor.GetPreset();
		gEnv->pSystem->GetArchiveHost()->SaveBinaryBuffer(m_undoState, Serialization::SStruct(pPreset->GetConstants()));

		m_connection = QObject::connect(m_pParentWnd, &QWidget::destroyed, [this]()
		{
			m_pParentWnd = nullptr;
		});
	}

	~CUndoConstPropTreeCommand()
	{
		if (m_pParentWnd)
		{
			QObject::disconnect(m_connection);
		}
	}
private:
	virtual const char* GetDescription() override { return "Set Environment constant properties"; }

	virtual void        Undo(bool bUndo = true) override
	{
		if (!m_pParentWnd)
		{
			return;
		}

		if (bUndo)
		{
			ITimeOfDay::IPreset* const pPreset = m_envEditor.GetPreset();
			gEnv->pSystem->GetArchiveHost()->SaveBinaryBuffer(m_redoState, Serialization::SStruct(pPreset->GetConstants()));
		}

		ApplyState(m_undoState);
	}

	virtual void Redo() override
	{
		if (!m_pParentWnd)
		{
			return;
		}

		ApplyState(m_redoState);
	}

	void ApplyState(const DynArray<char>& state)
	{
		ITimeOfDay::IPreset* const pPreset = m_envEditor.GetPreset();
		gEnv->pSystem->GetArchiveHost()->LoadBinaryBuffer(Serialization::SStruct(pPreset->GetConstants()), state.data(), state.size());
		m_pParentWnd->OnChanged();
		m_pParentWnd->m_pCurves->Refresh(); // LUMETRI_CURVES
	}

	DynArray<char>            m_undoState;
	DynArray<char>            m_redoState;
	const CEnvironmentEditor& m_envEditor;
	CConstantsWidget*         m_pParentWnd;
	QMetaObject::Connection   m_connection;
};

CConstantsWidget::CConstantsWidget(CController& controller)
	: m_controller(controller)
{
	m_pPropertyTree = new QPropertyTreeLegacy(this);
	m_pPropertyTree->setHideSelection(false);
	m_pPropertyTree->setUndoEnabled(false, false);
	m_pPropertyTree->setMinimumWidth(300);

	// LUMETRI_CURVES
	m_pCurves = new CLumetriCurvePanel;
	m_pCurves->view->data = [this]() -> SLumetriCurves*
	{
		ITimeOfDay::IPreset* const pPreset = m_controller.GetEditor().GetPreset();
		return pPreset ? &pPreset->GetConstants().GetLumetriCurves() : nullptr;
	};
	m_pCurves->view->beginEdit = [this]() { OnBeginUndo(); };
	m_pCurves->view->endEdit = [this]() { OnChanged(); OnEndUndo(true); };
	m_pCurves->view->preview = [this]()
	{
		ITimeOfDay* const pTimeOfDay = m_controller.GetEditor().GetTimeOfDay();
		if (m_controller.GetEditor().GetPreset() == &pTimeOfDay->GetCurrentPreset())
			pTimeOfDay->Update(false, false);
	};
	m_pCurves->currentHour = [this]() { return m_controller.GetEditor().GetTimeOfDay()->GetTime(); };

	QVBoxLayout* const pLayout = new QVBoxLayout;
	pLayout->setContentsMargins(QMargins(0, 0, 0, 0));
	pLayout->addWidget(m_pPropertyTree);
	pLayout->addWidget(m_pCurves); // LUMETRI_CURVES
	setLayout(pLayout);

	connect(m_pPropertyTree, &QPropertyTreeLegacy::signalChanged, this, &CConstantsWidget::OnChanged);
	connect(m_pPropertyTree, &QPropertyTreeLegacy::signalBeginUndo, this, &CConstantsWidget::OnBeginUndo);
	connect(m_pPropertyTree, &QPropertyTreeLegacy::signalEndUndo, this, &CConstantsWidget::OnEndUndo);

	m_controller.signalAssetOpened.Connect(this, &CConstantsWidget::OnAssetOpened);
	m_controller.signalAssetClosed.Connect(this, &CConstantsWidget::OnAssetClosed);
	m_controller.signalPlaybackModeChanged.Connect(this, &CConstantsWidget::OnPlaybackModeChanged);

	if (m_controller.GetEditor().GetPreset())
	{
		// The window is opened through Window->Panels->... command
		OnAssetOpened();
	}
}

void CConstantsWidget::OnAssetOpened()
{
	auto& editor = m_controller.GetEditor();
	m_pPropertyTree->attach(Serialization::SStruct(editor.GetPreset()->GetConstants()));
	RestoreTreeState(editor, m_pPropertyTree, "ConstantsTree");
	m_pCurves->Refresh(); // LUMETRI_CURVES
}

void CConstantsWidget::OnAssetClosed()
{
	SaveTreeState(m_controller.GetEditor(), m_pPropertyTree, "ConstantsTree");
	m_pPropertyTree->detach();
	m_pCurves->view->update(); // LUMETRI_CURVES
}

void CConstantsWidget::OnBeginUndo()
{
	GetIEditor()->GetIUndoManager()->Begin();
	GetIEditor()->GetIUndoManager()->RecordUndo(new CUndoConstPropTreeCommand(m_controller.GetEditor(), this));
}

void CConstantsWidget::OnEndUndo(bool acceptUndo)
{
	if (acceptUndo)
	{
		GetIEditor()->GetIUndoManager()->Accept("Update Environment Constants");
	}
	else
	{
		GetIEditor()->GetIUndoManager()->Cancel();
	}
}

void CConstantsWidget::OnChanged()
{
	auto& editor = m_controller.GetEditor();
	ITimeOfDay* const pTimeOfDay = editor.GetTimeOfDay();

	if (editor.GetPreset() == &pTimeOfDay->GetCurrentPreset())
	{
		m_pPropertyTree->revert();
		pTimeOfDay->ConstantsChanged();
		editor.GetAssetBeingEdited()->SetModified(true);
	}
}

void CConstantsWidget::OnPlaybackModeChanged(PlaybackMode newMode)
{
	m_pPropertyTree->setEnabled(newMode == PlaybackMode::Edit);
	m_pCurves->setEnabled(newMode == PlaybackMode::Edit); // LUMETRI_CURVES
}

void CConstantsWidget::closeEvent(QCloseEvent* pEvent)
{
	pEvent->accept();

	m_controller.signalAssetOpened.DisconnectObject(this);
	m_controller.signalAssetClosed.DisconnectObject(this);
	m_controller.signalPlaybackModeChanged.DisconnectObject(this);
}
