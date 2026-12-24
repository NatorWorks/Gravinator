#pragma once
#include "mainwindow.h"
bool textDialog(QWidget *p, Obj *o, double *height);
void grblDialog(MainWindow *w);
void calibrateDialog(MainWindow *w);
void materialTestDialog(MainWindow *w);
void firmwareDialog(MainWindow *w);
// Removes program, USB rule and (if wanted) personal data. Returns true when Gravinator is gone and has to end now.
bool uninstallDialog(MainWindow *w);
QString settingName(int n);
