from dashboard import *
from PySide6 import QtWidgets as W
from matplotlib.backends.backend_qtagg import FigureCanvasQTAgg
from datetime import datetime
import sys
class Window(W.QMainWindow):
    def __init__(self):
        super().__init__();self.resize(1380,800);self.setWindowTitle('KXBTC15M | Short rebalancing | Offline')
        root=W.QWidget();self.setCentralWidget(root);self.box=W.QHBoxLayout(root)
        self.setStyleSheet('QWidget{font-size:14px;color:#163957;background:#f1f6fa} QLineEdit,QComboBox{padding:5px;background:white} QPushButton{padding:10px;background:#006960;color:white}')
        panel=W.QWidget();panel.setFixedWidth(310);self.box.addWidget(panel);side=W.QVBoxLayout(panel)
        side.addWidget(W.QLabel('KXBTC15M   /   SHORT YES VIA NO'))
        form=W.QFormLayout();side.addLayout(form);self.inputs={}
        for (k,v),label in zip(DEFAULT.items(),LABELS):
            if k=='lag':
                x=W.QComboBox();x.addItems(['0','25','100','250','500']);x.setCurrentText(str(v))
            else:x=W.QLineEdit(str(v))
            form.addRow(label,x);self.inputs[k]=x
        btn=W.QPushButton('Run backtest');btn.clicked.connect(self.execute);side.addWidget(btn)
        self.pick=W.QComboBox();self.pick.addItems(load()[4].ticker.tolist());side.addWidget(W.QLabel('Inspect position by interval'));side.addWidget(self.pick)
        btn=W.QPushButton('Save CSVs and chart');btn.clicked.connect(self.export);side.addWidget(btn)
        self.note=W.QLabel('Charts show the last completed run.');self.note.setWordWrap(True);side.addWidget(self.note);side.addStretch()
        self.canvas=None;self.pick.currentIndexChanged.connect(self.draw);self.execute()
    def execute(self):
        try:
            self.result=run(**{k:int(v.currentText() if k=='lag' else v.text()) for k,v in self.inputs.items()})
            self.draw();self.note.setText('Charts show the last completed run.')
        except ValueError as e:self.note.setText(str(e))
    def draw(self,*args):
        if self.canvas:self.box.removeWidget(self.canvas);self.canvas.deleteLater()
        self.canvas=FigureCanvasQTAgg(chart(self.result,self.pick.currentIndex()));self.box.addWidget(self.canvas,1)
    def export(self):
        dest=ROOT/'results'/datetime.now().strftime('%Y%m%d_%H%M%S_%f')
        save(self.result,dest);self.canvas.figure.savefig(dest/'chart.png',dpi=140);self.note.setText(str(dest))
if __name__=='__main__':
    app=W.QApplication(sys.argv);w=Window();w.show();sys.exit(app.exec())
