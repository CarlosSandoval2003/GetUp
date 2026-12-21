#pragma once
#include <QPointer>
#include <QQuickItem>
#include <QWindow>
#include <QtQml/qqmlregistration.h>

// Placeholder item for the native video surface (PLAN 3.3). It owns a child QWindow whose HWND the
// engine draws into; the item only keeps that window sized over its own rectangle. No pixel ever
// passes through Qt. Native children paint above Qt Quick content, so nothing may overlap this item.
// It knows nothing about libobs: the owner listens to the signals below and attaches the engine.
class PreviewHost : public QQuickItem {
	Q_OBJECT
	QML_ELEMENT
	Q_PROPERTY(bool surfaceVisible READ surfaceVisible NOTIFY surfaceVisibleChanged)
public:
	explicit PreviewHost(QQuickItem *parent = nullptr);
	~PreviewHost() override;

	bool surfaceVisible() const { return surfaceVisible_; }
	// True once surfaceReady was emitted and the window still exists: a late subscriber uses this to catch up.
	bool surfaceIsReady() const { return readyEmitted_; }
	quintptr nativeHandle() const; // HWND, 0 until the window exists
	QSize physicalSize() const;    // child client size in device pixels

signals:
	// Emitted (direct connection expected) when the HWND exists / its pixel size changed.
	void surfaceReady(quintptr hwnd, int pixelWidth, int pixelHeight);
	void surfaceResized(int pixelWidth, int pixelHeight);
	// The window is about to be destroyed: the owner must release everything bound to the HWND now.
	void surfaceAboutToBeDestroyed();
	// Item and window are visible and not minimized; false = stop drawing the display.
	void surfaceVisibleChanged(bool visible);

protected:
	void itemChange(ItemChange change, const ItemChangeData &data) override;
	void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;

private:
	void attach(QQuickWindow *w);
	void detach();
	void sync(); // geometry + visibility, cheap when nothing changed

	QWindow *child_ = nullptr;
	QPointer<QQuickWindow> host_;
	QRect lastRect_;
	bool surfaceVisible_ = false;
	bool readyEmitted_ = false;
	QSize lastPixels_;
};
