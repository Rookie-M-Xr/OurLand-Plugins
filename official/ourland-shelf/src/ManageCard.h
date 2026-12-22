#pragma once

#include <QFrame>

// Shared light rounded card used by ManageWindow and the shelf popups.
// The fill and 1px stroke are painted through a rounded clip so Fusion
// cannot leak a square background at the four corners.
class ManageCard : public QFrame
{
    Q_OBJECT

public:
    explicit ManageCard(QWidget *parent = nullptr);

protected:
    void paintEvent(QPaintEvent *event) override;
};
