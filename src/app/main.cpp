#include <QCoreApplication>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QTimer>

int main(int argc, char *argv[])
{
	QGuiApplication app(argc, argv);
	QGuiApplication::setApplicationName("GetUp");

	QQmlApplicationEngine engine;
	QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
			 [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
	engine.loadFromModule("GetUp", "Main");

	// --smoke: used by ctest; exits 0 once the QML scene has been created.
	if (app.arguments().contains("--smoke")) {
		if (engine.rootObjects().isEmpty())
			return 1; // local QML loads synchronously, so empty means the scene failed
		QTimer::singleShot(0, &app, &QCoreApplication::quit);
	}
	return app.exec();
}
