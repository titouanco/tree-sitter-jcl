//PAYROLL  JOB (ACCT,1234),'J. O''BRIEN',CLASS=A,MSGCLASS=X,            00010000
//             NOTIFY=&SYSUID,REGION=0M
//* a comment
/*JOBPARM SYSAFF=*
/*ROUTE PRINT LOCAL
//         JCLLIB ORDER=(MY.PROCLIB,       first library
//* interleaved comment
//             SYS1.PROCLIB)
//         EXPORT SYMLIST=(HLQ,ENV)
//         SET HLQ=PROD.PAY,ENV='P''1',EMPTY=
//MYPROC   PROC MEM=,LIB=&HLQ..LOAD
//RUN      EXEC PGM=&MEM,PARM='A=&ENV.,B&&C',COND=((4,LT,STEP1),EVEN)
//STEPLIB  DD DISP=SHR,DSN=&LIB
//         DD DISP=SHR,DSN=SYS1.&SYSNAME(1:2).LIB(&MEM)
//         PEND
//STEP1    EXEC MYPROC,MEM=PAY001,PARM.RUN='A STRING THAT GOES ON UP TO COLUM
//             N 71'
//RUN.IN   DD DSN=GDG.BASE(+1),DISP=(,CATLG,DELETE),UNIT=SYSDA,
//            SPACE=(CYL,(1,,5),RLSE),VOL=SER=(A1,B2),
//            DCB=(RECFM=FB,LRECL=80)  trailing comment
//TMP      DD DSN=&&WORK(MEM),DISP=(MOD,PASS)
//REF      DD DSN=*.STEP1.RUN.IN,VOL=REF=*.STEP1.DD1
//SYSOUT   DD SYSOUT=*
//DUMMY    DD DUMMY   comment continued through column 72              X
//            rest of the comment
//SYSIN    DD *
  SORT FIELDS=(1,4,CH,A)

/*
//SYSUT1   DD DATA,DLM='$$'
//NOT      JCL
/*
$$
//         IF (STEP1.RC > 4 | STEP1.RUN.ABENDCC = S0C4) &
//            NOT ABEND THEN     comment
//STEP2    EXEC PGM=IEFBR14
//         ELSE
//         ENDIF
//         F CICS,'CEMT I TASK'
//
